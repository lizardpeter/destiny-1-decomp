# SPDX-License-Identifier: GPL-2.0-or-later
"""Changed copies of the game's own package files (build 56578), made on this PC from this PC's game.

The explorer needs two small changes to reach zones no activity leads to any more:
  * a slice descriptor (class 808008F0) names a map and one of its zones by number: another number, another zone;
  * a world's scenario names its map ("moon"): with "moon_hive_raid1" there, the same world stands on the old Moon.
Nothing in the game folder is touched. The changed copy goes into the emulator's own mods folder
(<game folder>-mods/packages/<same file name>), which it reads before the game's file, and is taken away afterwards.

File layout, as the game's loader reads it (little endian):
  0x20 patch number (the _N of the file name)      0xb4 entries: count, offset      0xd0 blocks: count, offset
  0xbc sha1 of the entry table    0xd8 sha1 of the block table    0x13c file length
  entry, 16 bytes: class, type bits, then a u64: first block | (start in it / 16) << 14 | size << 28
  block, 32 bytes: offset, size, patch number of the file it lies in, flags (1 packed, 2 encrypted), sha1
A changed entry gets a new, plain block at the end of the newest file; everything else stays byte for byte.
"""
import hashlib, os, re, struct

ENTRIES, BLOCKS, BLOCK, HEAD_SHA_E, HEAD_SHA_B, LENGTH = 0xB4, 0xD0, 0x40000, 0xBC, 0xD8, 0x13C


class PackageError(Exception):
    pass


def tag_parts(tag):
    """(package id, entry number) of a tag hash."""
    return (tag - 0x80800000) >> 13 & 0x3FFF, tag & 0x1FFF


class Package:
    def __init__(self, path):
        self.path, self.raw = path, open(path, 'rb').read()
        r = self.raw
        if len(r) < 0x140:
            raise PackageError(f'{os.path.basename(path)}: too short')
        self.patch = struct.unpack_from('<H', r, 0x20)[0]
        self.id = struct.unpack_from('<H', r, 4)[0]
        self.n_entries, self.off_entries = struct.unpack_from('<II', r, ENTRIES)
        self.n_blocks, self.off_blocks = struct.unpack_from('<II', r, BLOCKS)
        end_e, end_b = self.off_entries + 16 * self.n_entries, self.off_blocks + 32 * self.n_blocks
        if not (0x140 <= self.off_entries and end_e <= len(r) and end_b <= len(r)):
            raise PackageError(f'{os.path.basename(path)}: its tables lie outside the file')
        m = re.search(r'_(\d+)\.pkg$', os.path.basename(path), re.I)
        if m and int(m.group(1)) != self.patch:
            raise PackageError(f'{os.path.basename(path)}: says it is patch {self.patch}')
        if hashlib.sha1(r[self.off_entries:end_e]).digest() != r[HEAD_SHA_E:HEAD_SHA_E + 20] \
                or hashlib.sha1(r[self.off_blocks:end_b]).digest() != r[HEAD_SHA_B:HEAD_SHA_B + 20]:
            raise PackageError(f'{os.path.basename(path)}: its tables do not match their checksums (already changed?)')

    def entry(self, i):
        if not 0 <= i < self.n_entries:
            raise PackageError(f'no entry {i:#x}')
        cls, bits, loc = struct.unpack_from('<IIQ', self.raw, self.off_entries + 16 * i)
        return {'class': cls, 'bits': bits, 'block': loc & 0x3FFF, 'at': (loc >> 14 & 0x3FFF) * 16, 'size': loc >> 28 & 0x3FFFFFFF}

    def block(self, i):
        off, size, patch, flags = struct.unpack_from('<IIHH', self.raw, self.off_blocks + 32 * i)
        return {'offset': off, 'size': size, 'patch': patch, 'flags': flags}

    def plain(self, i):
        """The bytes of entry `i` when they lie unpacked in this very file, else None."""
        e = self.entry(i)
        out, block, at, left = b'', e['block'], e['at'], e['size']
        while left:
            if block >= self.n_blocks:
                return None
            b = self.block(block)
            if b['patch'] != self.patch or b['flags'] & 3:
                return None
            take = min(left, b['size'] - at)
            if take <= 0:
                return None
            out += self.raw[b['offset'] + at:b['offset'] + at + take]
            left, block, at = left - take, block + 1, 0
        return out

    def replaced(self, changes):
        """The whole file again with the entries `changes` ({number: new bytes}) in a new plain block."""
        if not changes:
            return self.raw
        body, place = bytearray(), {}
        for i, data in sorted(changes.items()):
            self.entry(i)
            place[i] = len(body)
            body += data + b'\0' * (-len(data) % 16)
        if len(body) > BLOCK:
            raise PackageError('the changes do not fit one block')
        if self.n_blocks + 1 > 0x3FFF:
            raise PackageError('no room for another block')
        # the block table is padded up to the first block that lies in this file: one more line fits there, nothing has to move
        line = self.off_blocks + 32 * self.n_blocks
        data = [b['offset'] for b in map(self.block, range(self.n_blocks)) if b['patch'] == self.patch]
        if any(self.raw[line:line + 32]) or (data and line + 32 > min(data)) or line + 32 > len(self.raw):
            raise PackageError('no room behind the block table')
        out = bytearray(self.raw)
        while len(out) % 0x800:
            out += b'\0'
        data_at = len(out)
        out[line:line + 32] = struct.pack('<IIHH', data_at, len(body), self.patch, 0) + hashlib.sha1(bytes(body)).digest()
        out += body
        while len(out) % 0x800:
            out += b'\0'
        for i, data in changes.items():
            e = self.entry(i)
            struct.pack_into('<IIQ', out, self.off_entries + 16 * i, e['class'], e['bits'],
                             self.n_blocks | place[i] // 16 << 14 | len(data) << 28)
        struct.pack_into('<I', out, BLOCKS, self.n_blocks + 1)
        out[HEAD_SHA_E:HEAD_SHA_E + 20] = hashlib.sha1(bytes(out[self.off_entries:self.off_entries + 16 * self.n_entries])).digest()
        out[HEAD_SHA_B:HEAD_SHA_B + 20] = hashlib.sha1(bytes(out[self.off_blocks:line + 32])).digest()
        struct.pack_into('<I', out, LENGTH, len(out))
        return bytes(out)


def newest(folders, package_id):
    """The newest file of a package in the game's package folders (base game and update): its patch number decides."""
    best = None
    want = re.compile(rf'_{package_id:04x}_(\d+)\.pkg$', re.I)
    for d in folders:
        for n in os.listdir(d) if os.path.isdir(d) else ():
            m = want.search(n)
            if m and (best is None or int(m.group(1)) > best[0]):
                best = (int(m.group(1)), os.path.join(d, n))
    if not best:
        raise PackageError(f'package {package_id:04x} is not in the game folder')
    return best[1]


def zone_descriptor(old, bubble):
    """A slice descriptor (class 808008F0) that names zone `bubble` of the same map; all else as it is."""
    if len(old) < 0x30 or struct.unpack_from('<Q', old, 0)[0] != len(old):
        raise PackageError('not a slice descriptor')
    out = bytearray(old)
    struct.pack_into('<I', out, 0x18, bubble)
    return bytes(out)


def fnv(name):
    h = 0x811C9DC5
    for c in name.encode():
        h = h * 0x01000193 & 0xFFFFFFFF ^ c
    return h


def _states(d):
    """Offsets of the zone states in a scenario record: per zone a list, 0x3C bytes each (0x75EF7D reads them this way)."""
    n = struct.unpack_from('<Q', d, 0x48)[0]
    zones = 0x50 + struct.unpack_from('<q', d, 0x50)[0]
    if n > 64 or struct.unpack_from('<Q', d, zones)[0] != n:
        raise PackageError('the scenario does not look the way build 56578 has it')
    for i in range(n):
        at = zones + 0x10 + 0x18 * i
        count = struct.unpack_from('<Q', d, at + 8)[0]
        if count:
            first = at + 0x10 + struct.unpack_from('<q', d, at + 0x10)[0]
            if struct.unpack_from('<Q', d, first)[0] != count or first + 0x10 + 0x3C * count > len(d):
                raise PackageError('the scenario does not look the way build 56578 has it')
            yield from (first + 0x10 + 0x3C * k for k in range(count))


def scenario_private(old):
    """A world's scenario record with every zone private: no public session is looked for on the way from zone to zone."""
    out = bytearray(old)
    for at in _states(old):
        if struct.unpack_from('<I', old, at + 0x0C)[0]:        # 1 = public, then the three numbers of its session
            out[at + 0x0C:at + 0x1C] = bytes(16)
    return bytes(out)


def scenario_on_map(old, was, now, map_hash):
    """A world's scenario record with map `now` in place of map `was`. Its map name is the last text of the record."""
    at = 0x30 + struct.unpack_from('<q', old, 0x30)[0]
    end = at + len(was) + 1
    if struct.unpack_from('<Q', old, 0)[0] != len(old) or struct.unpack_from('<I', old, 0x38)[0] != map_hash \
            or old[at:end] != was.encode() + b'\0' or struct.unpack_from('<Q', old, at - 8)[0] != len(was) + 1 \
            or end != len(old) or struct.unpack_from('<I', old, 0x20)[0] != fnv(was):
        raise PackageError('the scenario does not look the way build 56578 has it')
    out = bytearray(old[:at]) + now.encode() + b'\0'
    struct.pack_into('<Q', out, at - 8, len(now) + 1)
    struct.pack_into('<I', out, 0x20, fnv(now))
    struct.pack_into('<Q', out, 0, len(out))
    return bytes(out)


def sha1(path):
    with open(path, 'rb') as f:
        return hashlib.sha1(f.read()).hexdigest()
