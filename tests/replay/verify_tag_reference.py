"""Compare tag-relative addressing, target comparisons and callbacks during relocation."""
import ctypes as C
import random
import struct

import replay
from memory_calls import Calls, P, U8, U32, U64

SPECS = [
    ("00073b50", "tag_reference_compare", U8, P, U32, U32),
    ("00073c10", "tag_reference_with_target", P, P, P, U32),
    ("00073c60", "tag_reference_relocate", None, P, U64, U64, U64, U64, P),
    ("00073d50", "tag_reference_set_offset", None, P, U64),
    ("00073d70", "tag_reference_matches", U8, P, U32),
    ("00073d90", "tag_reference_equal", U8, P, P),
    ("00073e50", "tag_reference_from_address", None, P, U32, U64, U32),
    ("00073ed0", "tag_reference_from_offset", None, P, U32, U64, U32),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x73b50)
    buf = C.create_string_buffer(0x2000)
    base = C.addressof(buf)
    src, out, visitor = base + 16, base + 64, base + 128
    t.watch(base, len(buf))
    t.globals(0x1a238a0, 8)
    t.stub(0xe8020, U8, [U64, U64], lambda *_: result)
    callback = C.CFUNCTYPE(None, P, U32, U64)(lambda *a: t.log.append(("visit", a, C.string_at(src, 16))))
    struct.pack_into("<Q", t.mem.view, 0x1a238a0, base + 0x100)

    for i in range(1024):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        struct.pack_into("<Q", buf, 0x100, base + 0x200)
        struct.pack_into("<Q", buf, 128, visitor + 8)
        struct.pack_into("<Q", buf, 128 + 48, C.cast(callback, P).value)
        tags, data = [], []
        for pool in range(4):
            stride = rng.choice([32, 48, 64])
            raw = base + 0x600 + 0x400 * pool
            struct.pack_into("<Q", buf, 0x210 + pool * 64, raw)
            struct.pack_into("<II", buf, 0x230 + pool * 64, stride, 31)
            item = rng.randrange(12)
            skip = rng.choice([0, 8, 16, 24])
            ptr = raw + item * stride
            U64.from_address(ptr + 8).value = skip
            if skip:
                U32.from_address(ptr + 8 - skip).value = i % 2
            data.append(ptr - skip)
            tags.append((pool << 13) | item | rng.choice([0, 0x2000000, 0x80000000]))
        owner, target, candidate = tags[:3]
        result = i & 1
        t.check("tag_reference_from_address", src, owner, rng.getrandbits(64), target)
        t.check("tag_reference_from_offset", out, owner, rng.getrandbits(64), target)
        if i % 7 == 0:
            U32.from_address(src).value = 0xffffffff
        t.check("tag_reference_compare", src, candidate, target)
        t.check("tag_reference_matches", src, candidate)
        t.check("tag_reference_with_target", out, src, rng.choice(tags))
        if i % 3 == 0:
            U64.from_address(out + 8).value ^= 1
        if i % 5 == 0:
            U32.from_address(out).value ^= 1
        t.check("tag_reference_equal", src, out)
        start = data[0] + rng.choice([-64, 0, 64, 512])
        dest = data[0] + rng.choice([-128, -32, 0, 64, 1024])
        end = start + 128
        limit = dest + rng.choice([0, 32, 64, 128, 256])
        old = start + data[0] - dest if dest <= data[0] < limit else data[0]
        p = rng.choice([start - 1, start, start + 32, end - 1, end, rng.getrandbits(64)])
        t.check("tag_reference_set_offset", src, (p - old) & ((1 << 64) - 1))
        t.check("tag_reference_relocate", src, start, end, dest, limit, visitor)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("memory_blocks_probe.cpp", tmp, ["evil/shared/engine/source/engine/tag/tag_reference.cpp"])
        with replay.map_image(eboot) as mem:
            t = Calls(mem, lib, SPECS)
            compare(t)
            print(f"tag_reference.cpp: {t.calls} comparisons, including all watched bytes and call traces")
