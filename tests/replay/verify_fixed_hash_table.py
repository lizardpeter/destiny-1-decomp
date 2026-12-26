"""Replay the fixed table on aligned and unaligned storage, with collisions and duplicate keys."""
import ctypes as C
import random
import sys

from memory_calls import P, U8, U32, U64, run

SPECS = [
    ("000764c0", "fixed_table_bytes", U64, U64, U32, U32),
    ("000764f0", "fixed_table_clear", None, P),
    ("00076570", "fixed_table_init", P, U64, U32, U32, P, P, P, U32),
    ("000766a0", "fixed_table_insert", U8, P, U64, P),
    ("00076730", "fixed_table_find", U64, P, U64, P),
    ("00076800", "fixed_table_callbacks", None, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x764c0)
    buf = C.create_string_buffer(4096)
    base = C.addressof(buf)
    t.watch(base, len(buf))
    t.stub(0x12aa980, P, [P, U32, U64], C.memset)
    t.stub(0x12aa7c0, P, [P, P, U64], C.memmove)

    @C.CFUNCTYPE(U32, U64)
    def bucket(key):
        t.log.append(("bucket", key))
        return (key & 3) | 0x80000000

    @C.CFUNCTYPE(U32, U64)
    def same(key):
        t.log.append(("same", key))
        return 7

    @C.CFUNCTYPE(U8, U64, U64)
    def equal(a, b):
        t.log.append(("equal", a, b))
        return (a & 0xffff) == (b & 0xffff)

    for i in range(384):
        buf.raw = rng.randbytes(len(buf))
        n = rng.choice((0, 1, 2, 4, 7, 8, 12, 16, 96, 100, 101, 104, 139))
        buckets, capacity = rng.randrange(1, 13), rng.randrange(13)
        have = base + (i % 8)
        padding = (-have) & 7
        size = t.check("fixed_table_bytes", n, buckets, capacity) + padding
        t.check("fixed_table_bytes", rng.getrandbits(64), rng.getrandbits(32), rng.getrandbits(32))
        args = n, buckets, capacity, bucket, equal, have
        if t.check("fixed_table_init", *args, size - 1):
            raise AssertionError("one byte short")
        if padding:
            # The reported size is smaller than the padding. The real buffer remains ample.
            if t.check("fixed_table_init", *args, padding - 1) != have + padding:
                raise AssertionError("alignment subtraction changed")
        table = t.check("fixed_table_init", *args, size)
        if table != have + padding:
            raise AssertionError("exact fit")
        if i % 2:
            t.check("fixed_table_callbacks", table, same, equal)
        keys = []
        for step in range(capacity + 2):
            key = rng.choice((0, 1, 17, 0x10001, rng.getrandbits(64)))
            keys.append(key)
            ok = t.check("fixed_table_insert", table, key, base + 0xc00 + step * 8)
            if ok != (step < capacity):
                raise AssertionError("free list length")
            t.check("fixed_table_find", table, key, base + 0xe00 + step % 3)
        for key in keys + [0xfff8]:
            t.check("fixed_table_find", table, key, None)
            t.check("fixed_table_find", table, key, base + 0xe00)
        t.check("fixed_table_clear", table)
        t.check("fixed_table_find", table, keys[0], base + 0xe00)
        t.check("fixed_table_insert", table, keys[0], base + 0xc00)


def main(eboot):
    run(eboot, "../containers/fixed_hash_table.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
