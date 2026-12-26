"""Replay both directions of ring wrapping and compare every copy and touched byte."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U64, run

I = C.c_int32
SPECS = [
    ("00078ce0", "byte_ring_init", None, P, I, P),
    ("00078d20", "byte_ring_detach", None, P),
    ("00078d70", "byte_ring_empty", U8, P),
    ("00078d80", "byte_ring_fits", U8, P, I),
    ("00078db0", "byte_ring_append", I, P, I, P),
    ("00078e80", "byte_ring_read", None, P, I, I, P),
    ("00078f20", "byte_ring_pop", I, P, I, P),
    ("00079230", "sequence_window_size", I, P),
    ("00079240", "sequence_window_full", U8, P),
    ("00079250", "sequence_window_empty", U8, P),
    ("00079270", "sequence_window_next", I, P),
    ("00079290", "sequence_window_index", I, P, I),
    ("000792c0", "sequence_window_reset", None, P, U8, I),
    ("000792e0", "sequence_window_consume", I, P, I),
    ("00079310", "sequence_window_extend", None, P, I),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x78ce0)
    buf = C.create_string_buffer(768)
    base = C.addressof(buf)
    t.watch(base, len(buf))

    def copy(dst, src, size):
        if not all(base <= a <= base + len(buf) - size for a in (src, dst)):
            raise AssertionError((dst, src, size))
        return C.memmove(dst, src, size)

    t.stub(0x12aa7c0, P, [P, P, U64], copy)
    for i in range(2048):
        buf.raw = rng.randbytes(len(buf))
        ring = base + 256
        store = base + (64 if i % 2 else 320)
        cap = rng.randint(1, 96)
        t.check("byte_ring_init", ring, cap, None)
        t.check("byte_ring_init", ring, cap, store)
        head = rng.randrange(cap)
        used = rng.choice((0, cap, rng.randint(0, cap)))
        struct.pack_into("<ii", buf, 272, head, used)
        n = rng.choice((0, 1, cap - used, cap, cap + 1, rng.randint(0, cap)))
        out = base + 592 if i % 5 else None
        t.check("byte_ring_empty", ring)
        t.check("byte_ring_fits", ring, n)
        t.check("byte_ring_fits", ring, rng.choice((-1, 0x7fffffff, -0x80000000)))
        t.check("byte_ring_append", ring, n, base + 448)
        t.check("byte_ring_read", ring, rng.randrange(cap), n, out)
        t.check("byte_ring_pop", ring, n, out)
        t.check("byte_ring_detach", ring)

        w = base + 160
        start = rng.choice((0, -1, 0x7fffffff, -0x80000000, rng.randint(-100, 100)))
        size = rng.randrange(100)
        struct.pack_into("<iIIiii", buf, 164, cap, (start + size) & 0xffffffff,
                         start & 0xffffffff, rng.randint(1, 96), head, rng.choice((0, size)))
        seq = start + rng.choice((-1, 0, 1, size, size + 1, rng.randint(0, size)))
        for name in ("size", "full", "empty", "next"):
            t.check("sequence_window_" + name, w)
        t.check("sequence_window_index", w, seq)
        t.check("sequence_window_consume", w, seq)
        t.check("sequence_window_extend", w, seq + 1)
        t.check("sequence_window_reset", w, i & 255, start)


def main(eboot):
    run(eboot, "../containers/ring_buffer.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
