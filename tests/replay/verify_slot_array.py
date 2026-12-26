"""Slot links, occupancy and list snapshots against full native memory images."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("00076970", "slot_array_init", None, P, U32, U32, U16, P, P, U64, U8),
    ("00076a10", "slot_array_reset", None, P),
    ("000b06b0", "fixed_pool_reset", None, P),
    ("00076b40", "index_chain_snapshot", P, U64, U32, P, U16),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x76970)
    buf = C.create_string_buffer(0x6000)
    base = C.addressof(buf)
    t.watch(base, len(buf))

    def clear(p, b, n):
        if p < base or p + n > base + len(buf):
            raise AssertionError("unexpected clear range")
        # The second bitmap clear must see the bits already cleared by the slot loop.
        if n < 1024:
            t.log.append(("pre-clear", C.string_at(p, n)))
        return C.memset(p, b, n)

    t.stub(0x12aa980, P, [P, U32, U64], clear)
    t.stub(0x12aacb0, P, [U64], lambda _: base + 0x3000)
    for i in range(1024):
        buf.raw = rng.randbytes(len(buf))
        slots, data = base + 0x80, base + 0x400
        bitmap = base + 0x100 if i % 3 else None
        stride = rng.choice((4, 5, 8, 19, 32))
        offset = rng.randrange(stride - 3)
        count = rng.choice((0, 1, 2, 31, 32, 33, 63, 64, 65, rng.randrange(256)))
        bitmap_bytes = 24 + (count + 31) // 32 * 4 + rng.randrange(8)
        t.check("slot_array_init", slots, stride, offset, count, data, bitmap, bitmap_bytes, i % 2)
        for name, ptr in (("slot_array_reset", slots), ("fixed_pool_reset", base)):
            struct.pack_into("<H", buf, 0x9e, rng.choice((0xfffe, 0xffff, 0, 16)))
            C.memset(base + 0x118, 0xff, 64)
            C.memset(data, 0xae, count * stride)
            t.check(name, ptr)

        length = rng.choice((0, 1, 47, 1023, 1024, 1025, 1200))
        first = 0 if length else 0xffff
        for j in range(length):
            struct.pack_into("<H", buf, 0x400 + j * 4, j + 1 if j + 1 < length else 0xffff)
        if length and i % 19 == 0:
            struct.pack_into("<H", buf, 0x400 + (length - 1) * 4, 0)
        t.check("index_chain_snapshot", rng.getrandbits(64), rng.getrandbits(32), data, first)


def main(eboot):
    run(eboot, "slot_array.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
