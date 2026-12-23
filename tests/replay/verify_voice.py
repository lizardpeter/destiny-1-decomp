"""engine/platform/voice.cpp (the voice engine on the console's voice library) against the original (native replay,
replay.py): the same calls, talkers, ports and samples over random states; the engine's small helpers run as they are in
the image. The enhanced overrides (P0098) are checked by meaning against the PC's voice chat (native_voice.h): they never
reach the console's library, its ports, the lock or the thread. Their frames also go from one player to others through the
engine's own bit stream (trips), with bits of rubbish, small packets and cut ones.
"""
import ctypes as C
import struct
import sys

import replay

NAMES = [("00b48280", "voice_open"), ("00b489b0", "voice_close"), ("00b48ea0", "voice_tick"), ("00b48f80", "voice_local_join"),
         ("00b49040", "voice_local_leave"), ("00b490d0", "voice_local_channel"), ("00b49210", "voice_local_unmute"),
         ("00b49290", "voice_local_mute"), ("00b49310", "voice_packets"), ("00b49550", "voice_talker_leave"),
         ("00b49640", "voice_talker_mute"), ("00b496e0", "voice_packet"), ("00b499a0", "voice_local_speaks"),
         ("00b49ab0", "voice_ring_read"), ("00b49c00", "voice_talker_quiet"), ("00b4be30", "voice_queue_add"),
         ("00b4bf40", "voice_queue_waits"), ("00b4bfb0", "voice_queue_write"), ("00b4c260", "voice_queue_read"),
         ("00b4bde0", "voice_queue_clear"), ("00b0ace0", "packet_due")]
FUNCTIONS = [("ps4-0133", va, name) for va, name in NAMES]
CASES = 6000
PATCHED = [0x0023e010, 0x012aa980, 0x012aa7c0, 0x0023e240, 0x000f2c60, 0x000f2dc0, 0x00b48410, 0x000694d0, 0x000f83a0, 0x000f83f0,
           0x000ad9f0, 0x012abc30, 0x012abc40, 0x012abc50, 0x012abc60, 0x012abc70, 0x012abc80, 0x012abc90, 0x012abca0, 0x012abcb0,
           0x012abcc0, 0x012abcd0, 0x012abce0, 0x012abcf0, 0x012abd00, 0x012abd10, 0x012abd20, 0x012abd30, 0x012abd40, 0x012abd50,
           0x00244e40, 0x00b44f50, 0x00b4b130, 0x012aa7f0,
           0x00af5560, 0x00af5580]


def trips(lib):
    """The PC's frames from one player to two others (probe_trip): each gets all of them once and in order, as many in a
    packet as fit, and the sender's allowance grows by what they take."""
    first = (C.c_uint8 * 0x240)()
    kinds = set()
    for seed in range(3000):
        frames = [0, 1, 4, 12, 30][seed % 5]
        sizes = [[512] * 60, [512, 40, 1, 2, 230, 512, 512, 512] + [512] * 60, [90] * 200][seed % 3]
        cut = seed % 70 if seed % 4 == 0 else -1
        log = lib.probe_trip(seed, frames, (C.c_int32 * len(sizes))(*sizes), len(sizes), first, cut).decode()
        assert "past the end" not in log and "something else" not in log and "SCE" not in log, log
        lines = log.splitlines()
        k = lines.index("said, 0 bytes 1 count")
        said = [int(x.split()[2], 16) for x in lines[:k] if x.startswith("PC frame")]
        said = [x for x in said if x][:frames]
        assert len(said) == frames, log
        todo = {5: list(said), 6: list(said)}
        number, packet = {5: 0, 6: 0}, -1
        for x in lines[k + 1:]:
            w = x.split()
            if w[0] == "packet":
                assert not packet + 1 or not fits, log
                packet += 1
                slot, had, used, allowed = int(w[1]), int(w[3]), int(w[5]), int(w[7])
                assert had == bool(todo[slot]), log
                room, fits = sizes[packet] * 8 - 2, []
                for size in todo[slot]:
                    if room < 26 + size * 8: break
                    room -= 26 + size * 8
                    fits.append(size)
                assert used == (sizes[packet] * 8 - room if had else 0) and allowed == (used + 7) // 8 * 8, (log, packet)
                todo[slot] = todo[slot][len(fits):]
                kinds.add(min(len(fits), 3))
                assert [int(v) for v in w[9:]] == [bool(todo[5]), bool(todo[6]), 0], log
                if packet == 0 and cut >= 0:  # what a cut packet still has whole
                    room = min(cut, sizes[0]) * 8 - 1
                    whole = []
                    for size in fits:
                        if room < 26 + size * 8: break
                        room -= 26 + size * 8
                        whole.append(size)
                    fits = whole
            elif w[0] == "mark":
                assert x == "mark globals+6a50 3 1", log
            elif w[:2] == ["PC", "hear"]:
                assert x.startswith(f"PC hear 3 own {fits.pop(0):x} lost 0 gain 1.00"), log
        assert not fits and (sizes[0] == 90 or not any(todo.values())), log
    assert kinds == {0, 1, 2, 3}, kinds


def gates(lib):
    """Who is heard: the engine's own conditions, one by one (probe_gate)."""
    heard = "PC hear 3 own 13 lost 0 gain 0.75 1 0"
    for change in range(-1, 15):
        log = lib.probe_gate(change, 100).decode().splitlines()
        marked = change not in (0, 1, 4, 5, 11, 12, 13, 14)
        timed = marked and change not in (2, 6)
        plays = timed and change not in (3, 8, 9)
        want = ["mark globals+6a50 3 1"] * marked + [heard.replace("1 0", "0 1") if change == 10 else heard] * plays
        want.append(f"when {0x4444 if timed else 0:x} next {101 if plays else 100}")
        if not marked and log != want: raise AssertionError((change, log, want))
        assert log == want, (change, log, want)
    for due, lost in ((97, 3), (100, 0), (0xffff, 0), (101, None), (116, None), (117, 0)):
        log = lib.probe_gate(-1, due).decode()
        assert (f"lost {lost} " in log if lost is not None else "PC hear" not in log and f"next {due}" in log), (due, log)


def check(name, log):
    lines = log.splitlines()
    calls, (result, _, was, now) = lines[:-4], lines[-4:]
    assert not any(x.startswith(("SCE", "lock", "unlock", "thread", "begin", "pad")) for x in calls), log
    word = result.split()
    answer, is_open = int(word[1]), int(word[3])
    was, now = [float(x) for x in was.split()], [float(x) for x in now.split()]
    (opened, user, local, flags, number, slot, t_flags, t_next, quiet, p_number, p_size, in_mix, no_headset, others, to_quiet, room) = was
    (n_user, n_flags, n_number, g_user, g_talker, microphone, n_quiet, n_t_flags, n_t_next, local_id, frames, source_rate) = now
    slot = int(slot)
    player = opened and user == local
    if name == "voice_open":
        assert calls[0].startswith("arena image+282ee90 'voice engine orbis internal' 18c 4") and calls[1] == "set data+0 0 18c", log
        assert source_rate == 48000 and calls[2:] == ["PC start"] and is_open == 1 and (g_user, g_talker, n_user) == (-1, -1, -1), log
    elif name == "voice_close":
        assert calls == (["PC stop 1", "arena end image+282ee90"] if opened else []) and is_open == 0, log
    elif name == "voice_tick":
        assert calls == ([f"PC tick {int(others > 0)}"] if opened else []) and (not opened or microphone == slot % 2), log
    elif name == "voice_local_join":
        ok = opened and local == -1
        assert answer == ok and calls == ([f"PC send {int(not int(flags) & 1)}"] if ok else []), log
        if ok: assert (n_user, n_number, g_user, g_talker) == (user, 0, 0, local_id) and int(n_flags) == int(flags) | 2, log
    elif name == "voice_local_leave":
        assert answer == bool(player) and calls == (["PC send 0"] if player else []), log
        if player: assert (n_user, n_number, n_flags, g_talker) == (-1, 0xffff, 0, -1), log
    elif name == "voice_local_channel":
        assert answer == 0 and calls == (["PC silence -1"] if player else []), log
    elif name in ("voice_local_unmute", "voice_local_mute"):
        mute = name.endswith("_mute")
        assert answer == bool(player) and calls == ([f"PC send {int(not mute)}"] if player else []), log
        assert n_number == number and int(n_flags) == ((int(flags) & ~1 | mute) if player else flags), log
    elif name == "voice_packets":
        if not player or int(flags) & 1:
            assert answer == 0 and not calls and word[5] == "1234", log
        else:
            assert calls[0] == "PC link 0", log
            sizes = [int(x.split()[2], 16) for x in calls[1:]]
            sent = len(sizes) - 1  # (until there is none)
            assert all(sizes[:-1]) and not sizes[-1], log
            assert answer == 1 and int(word[5], 16) == 0 and int(word[7], 16) == int(sent > 0), log
            assert n_number == int(number) + sent & 0x7ff, log
    elif name == "voice_talker_leave":
        assert answer == opened and calls == ([f"PC silence {slot}"] if opened else []), log
        if opened: assert (n_quiet, n_t_flags, n_t_next) == (0, 0, 0xffff), log
    elif name == "voice_talker_mute":
        assert answer == opened and calls == ([f"PC silence {slot}"] if opened else []), log
        assert int(n_t_flags) == (int(t_flags) | 1 if opened else t_flags), log
    elif name == "voice_local_speaks":
        assert not calls and answer == bool(player and slot % 2), log
    elif name == "voice_ring_read":
        asked = [x for x in calls if x.startswith("PC mix")]
        got = int(word[7], 16)
        assert answer == 1 and len(calls) == len(asked) <= 1, log
        if asked: assert asked[0] == f"PC mix {slot} heard+0 {int(frames):x}" and got == (0 if slot % 2 else frames), log
        else: assert got == 0, log
    elif name == "packet_due":
        w = next(x for x in calls if x.startswith("due")).split()
        m = next(x for x in calls if x.startswith("machine")).split()
        due, voice, limited = int(w[1], 16), int(w[3]), int(w[7])
        paced, world, game, interval, urgent, wanted, closing = int(m[2]), int(m[4]), int(m[6]), int(m[8], 16), int(m[10]), int(m[12]), int(m[14])
        assert "wrote outside the table" not in calls, log
        assert voice or int(w[5]) == -1, log  # voice that waits is never put off
        if voice and not closing and limited == 7:
            assert due == (interval if paced and (world or game) else 0xbf800000), log  # with the game's packets, or at once
        return voice
    elif name == "voice_queue_clear":
        assert not calls, log
    elif name == "voice_talker_quiet":
        change = opened and quiet != to_quiet
        assert calls == ([f"PC gain {slot} {1 - to_quiet:.2f}"] if change else []) and n_quiet == (to_quiet if opened else quiet), log
    return None


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("voice_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/voice.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/voice.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        lib.probe_trip.argtypes = [C.c_uint64, C.c_int, C.c_void_p, C.c_int, C.c_void_p, C.c_int]
        lib.probe_trip.restype = lib.probe_gate.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            for which, (va, name) in enumerate(NAMES):
                seen = set()
                for case in range(CASES):
                    if lib.probe_faithful(int(va, 16), which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    seen.add(lib.probe_log(1).decode())
                assert len(seen) > (100 if which > 1 else 10), (name, len(seen))
                if name not in ("voice_packet", "voice_queue_add", "voice_queue_waits", "voice_queue_write", "voice_queue_read"):
                    kinds = {check(name, lib.probe_enhanced(int(va, 16), which, case).decode()) for case in range(CASES)}
                    assert name != "packet_due" or kinds == {0, 1}, kinds
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)
            trips(lib)
            gates(lib)
            print("frames between players: 3000 trips, 21 cases of who is heard", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
