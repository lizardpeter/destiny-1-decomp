# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address, offset and code site in this file is for build 56578 (the 01.33 eboot).
# Source: unverified. Read from the client's code in live lab sessions (emulator a5784ec); no Ghidra export or
# capture backs them yet. Re-derive before trusting them (see README.md).
"""The map a Private Match launch chose, read from the client's own lobby settings.

The lobby keeps its settings as u16 pairs {game type activity index, map activity index} followed by the option
values (found 14 Dec 09:37-09:42 by a differential scan, 56578 / emulator a5784ec: The Anomaly 131 -> Asylum 140 ->
Bannerfall 153 left 7 copies, each `9a01 9900` = Skirmish 410, Bannerfall 153). The game sends these to its fireteam
through the platform session, which the emulator does not carry, so the activity host never hears the map. This reads
every copy whose first u16 is the launched game type and whose second is a Crucible map's index, and takes the most
common map. No address is kept: the copies are found by value each launch.

CLI (py job): pmmap.py MODE_HASH -> prints the chosen map."""
import collections, ctypes, os, sys
from ctypes import wintypes as wt
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); MOD = os.path.dirname(HERE)
TSV = os.path.join(MOD, 'content', 'generated', 'worlds', 'activities.tsv')     # the mod's generated table, if any
if not os.path.exists(TSV):
    TSV = os.path.normpath(os.path.join(MOD, '..', '..', 'ps4', 'fixtures', '56578', 'worlds', 'activities.tsv'))
LO, HI, CHUNK = 0x100000000, 0x1000000000, 1 << 24  # 56578 eboot address, unverified


def table():
    """index -> (hash, name, world) for every row of the generated activity table."""
    out = {}
    for line in open(TSV, encoding='utf-8'):
        if line.startswith('#') or line.startswith('index'):
            continue
        c = line.rstrip('\n').split('\t')
        if len(c) > 4 and c[0].isdigit():
            out[int(c[0])] = (int(c[1], 16), c[2], c[4])
    return out


class _MBI(ctypes.Structure):
    _fields_ = [('BaseAddress', ctypes.c_void_p), ('AllocationBase', ctypes.c_void_p), ('AllocationProtect', wt.DWORD),
                ('PartitionId', wt.WORD), ('RegionSize', ctypes.c_size_t), ('State', wt.DWORD), ('Protect', wt.DWORD),
                ('Type', wt.DWORD)]


def chosen_map(proc_handle, mode_index, maps):
    """(map index or None, Counter of what the copies say). maps: the Crucible map indices."""
    votes = lobby(proc_handle, [mode_index], maps).get(mode_index, collections.Counter())
    return clear(votes), votes


def clear(votes):
    """The map the copies agree on, or None when no clear choice."""
    top = votes.most_common(2)
    if not top or top[0][1] < 3 or (len(top) > 1 and top[0][1] < 2 * top[1][1]):
        return None
    return top[0][0]


def lobby(proc_handle, modes, maps, regions=None):
    """{game type index: Counter(map index)} for every u16 pair {game type, map} in guest memory. At launch the lobby's
    copies are released (14 Dec 09:53: one copy of Asylum left), so this is read while the lobby is open."""
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualQueryEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.POINTER(_MBI), ctypes.c_size_t]
    k32.VirtualQueryEx.restype = ctypes.c_size_t
    k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    allowed = np.array(sorted(maps), dtype=np.uint16)
    wanted = np.array(sorted(modes), dtype=np.uint16)
    votes = collections.defaultdict(collections.Counter)
    opts = {}                                    # (game type, map) -> the option pairs of a lobby copy that has them
    addrs = []                                   # where each copy was found, for reread()
    # 14 Dec 20:30: regions=[(base, size)] scans only those (the regions the last full scan found copies in): a map
    # changed in the lobby is written as NEW copies, not over the old ones, so re-reading old addresses missed it
    # (18:21: you chose Rusted Lands, the host read The Anomaly 9 s before the full scan saw the change)
    def _regions():
        if regions is not None:
            for b_, n_ in regions:
                yield b_, n_
            return
        addr, mbi = LO, _MBI()
        while addr < HI and k32.VirtualQueryEx(proc_handle, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
            b_, n_ = mbi.BaseAddress or 0, mbi.RegionSize
            if mbi.State == 0x1000 and (mbi.Protect & 0xEE) and not (mbi.Protect & 0x100):
                yield b_, n_
            addr = b_ + n_
    found_regions = set()
    for base, size in _regions():
        if True:
            off = 0
            while off < size:
                n = min(CHUNK, size - off)
                buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
                if k32.ReadProcessMemory(proc_handle, ctypes.c_void_p(base + off), buf, n, ctypes.byref(got)) and got.value > 4:
                    a = np.frombuffer(buf.raw[:got.value // 2 * 2], dtype=np.uint16)
                    idx = np.nonzero(np.isin(a[:-3], wanted))[0]
                    # the lobby's copies sit on a 4-byte boundary and are followed by a small u32 or -1 (14 Dec 11:35,
                    # pmmapdbg.py): content that happens to hold the same pair is not (it diluted the vote at 11:33)
                    idx = idx[((base + off + 2 * idx) % 4) == 0]
                    if len(idx):
                        nxt = a[idx + 1]
                        after = a[idx + 2].astype(np.uint32) | (a[idx + 3].astype(np.uint32) << 16)
                        ok = np.isin(nxt, allowed) & ((after < 0x100) | (after == NO_OPTIONS))
                        for j, md, m in zip(idx[ok], a[idx][ok], nxt[ok]):
                            votes[int(md)][int(m)] += 1
                            addrs.append(base + off + 2 * int(j))
                            found_regions.add((base, size))
                            # the settings copy: u16 count, u16 0, then count pairs {u16 option, u16 value index}
                            n = int(a[j + 2]) if j + 3 < len(a) else 0
                            if 0 < n <= 8 and a[j + 3] == 0 and j + 4 + 2 * n <= len(a):
                                pairs = [(int(a[j + 4 + 2 * q]), int(a[j + 5 + 2 * q])) for q in range(n)]
                                if all(0 <= o < 256 and v < 64 for o, v in pairs):
                                    opts[(int(md), int(m))] = pairs
                off += CHUNK
    LAST_OPTIONS.clear(); LAST_OPTIONS.update(opts)
    LAST_ADDRS[:] = addrs
    if regions is None:
        LAST_REGIONS[:] = sorted(found_regions)
    return votes


# What follows a lobby copy's (mode, map) pair: an option count below 0x100, or 0xFFFF in both words (no options).
NO_OPTIONS = 0xFFFFFFFF


def read_copy(words, wanted, allowed):
    """One lobby copy at a found address, as 16-bit words: (mode, map, option pairs or None), or None when the words no
    longer look like a lobby pair for a wanted mode and an allowed map (the copy was reused)."""
    if len(words) < 4:
        return None
    after = words[2] | (words[3] << 16)
    if words[0] not in wanted or words[1] not in allowed or not (after < 0x100 or after == NO_OPTIONS):
        return None
    n, pairs = words[2], None
    if 0 < n <= 8 and words[3] == 0 and 4 + 2 * n <= len(words):
        p_ = [(words[4 + 2 * q], words[5 + 2 * q]) for q in range(n)]
        if all(0 <= o < 256 and v < 64 for o, v in p_):
            pairs = p_
    return words[0], words[1], pairs


def reread(proc_handle, modes, maps):
    """14 Dec 17:45: the same vote as lobby(), from only the copies the last lobby() scan found (a few bytes each,
    milliseconds instead of ~10 s), so a map changed just before the launch is seen in time (14:27: you switched to
    Rusted Lands and launched inside the 15 s between two full scans; the host took the old choice, The Anomaly).
    A copy whose bytes no longer look like a lobby pair is skipped; the next full scan finds the new ones."""
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    allowed, wanted = set(maps), set(modes)
    votes = collections.defaultdict(collections.Counter)
    for at in LAST_ADDRS:
        buf = ctypes.create_string_buffer(40); got = ctypes.c_size_t()
        if not k32.ReadProcessMemory(proc_handle, ctypes.c_void_p(at), buf, 40, ctypes.byref(got)) or got.value < 40:
            continue
        got_ = read_copy([int(x) for x in np.frombuffer(buf.raw, dtype=np.uint16)], wanted, allowed)
        if got_ is None:
            continue
        md, m, pairs = got_
        votes[md][m] += 1
        if pairs is not None:
            LAST_OPTIONS[(md, m)] = pairs
    return votes


LAST_OPTIONS = {}                                # the option pairs the last lobby() scan found, by (game type, map)
LAST_ADDRS = []                                  # 17:45: where the last lobby() scan found each copy
LAST_REGIONS = []                                # 20:30: the memory regions the last FULL scan found copies in


def option_table(proc_handle):
    """The Private Match option value lists, in content order: option N of a lobby setting is list N (14 Dec 12:15,
    optlists.py: Skirmish's (4,1) = list 4 [2500, 5000, ...] index 1 = 5000 and (0x11,2) = list 17 [300, ...] index 2 = 600 s;
    Control's (1,4) = list 1 index 4 = 20000 and (0x12,3) = 720 s, all as the lobby showed them). A list is tag
    0x80800184, u32 count, element tag 0x808012A5, 48-byte elements with the value as f32 first. The table is the
    longest run of such lists that follow each other closely; found by structure each time, no address kept."""
    k32 = ctypes.WinDLL('kernel32', use_last_error=True)
    k32.VirtualQueryEx.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.POINTER(_MBI), ctypes.c_size_t]
    k32.VirtualQueryEx.restype = ctypes.c_size_t
    k32.ReadProcessMemory.argtypes = [wt.HANDLE, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)]
    import struct
    tag, el = struct.pack('<I', 0x80800184), struct.pack('<I', 0x808012A5)
    lists = []                                   # (address, values)
    addr, mbi = LO, _MBI()
    while addr < HI and k32.VirtualQueryEx(proc_handle, ctypes.c_void_p(addr), ctypes.byref(mbi), ctypes.sizeof(mbi)):
        base, size = mbi.BaseAddress or 0, mbi.RegionSize
        if mbi.State == 0x1000 and (mbi.Protect & 0xEE) and not (mbi.Protect & 0x100):
            off = 0
            while off < size:
                n = min(CHUNK, size - off)
                buf = ctypes.create_string_buffer(n); got = ctypes.c_size_t()
                if k32.ReadProcessMemory(proc_handle, ctypes.c_void_p(base + off), buf, n, ctypes.byref(got)) and got.value:
                    d = buf.raw[:got.value]
                    i = 0
                    while True:
                        i = d.find(tag, i)
                        if i < 0:
                            break
                        if d[i + 12:i + 16] == el:
                            c = struct.unpack_from('<I', d, i + 4)[0]
                            if 0 < c < 64 and i + 20 + 48 * c <= len(d):
                                lists.append((base + off + i, [struct.unpack_from('<f', d, i + 20 + 48 * j)[0] for j in range(c)]))
                        i += 4
                off += CHUNK
        addr = base + size
    runs, cur = [], []
    for a_, v in lists:
        if cur and a_ - cur[-1][0] > 0x400:
            runs.append(cur); cur = []
        cur.append((a_, v))
    if cur:
        runs.append(cur)
    best = max(runs, key=len, default=[])
    return [v for _, v in best]


def limits(pairs, table):
    """(score limit, time limit s) from a lobby copy's option pairs: the lobby lists Score Limit then Time Limit first
    (its own order on screen), so the first pair is the score and the second the time."""
    def val(p_):
        o, v = p_
        return table[o][v] if o < len(table) and v < len(table[o]) else None
    sc = val(pairs[0]) if len(pairs) > 0 else None
    tm = val(pairs[1]) if len(pairs) > 1 else None
    return sc, (int(tm) if tm else None)


def main():
    sys.path.insert(0, HERE); sys.path.insert(0, os.path.join(MOD, 'lab')); sys.path.insert(0, os.path.join(MOD, 'director'))
    import lab
    g = lab.Game()
    t = table()
    h = int(sys.argv[1], 0)
    mode = next((i for i, r in t.items() if r[0] == h), None)
    maps = [i for i, r in t.items() if r[2].startswith('pvp_')]
    m, votes = chosen_map(g.p.h, mode, maps)
    print(f'game type {mode} ({t[mode][1] if mode in t else "?"}): map {m} ({t[m][1] + " / " + t[m][2] if m in t else "-"}); '
          f'copies {dict(votes)}')
    pairs = LAST_OPTIONS.get((mode, m))
    if pairs:
        opt = option_table(g.p.h)
        print(f'options {pairs}; option table {len(opt)} lists; score/time {limits(pairs, opt)}')


if __name__ == '__main__':
    main()
