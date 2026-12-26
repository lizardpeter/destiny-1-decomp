"""Replay the two-ended suballocator with a bounded, deterministic virtual-region provider."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("000b2b00", "pool_extend", U8, U32, U64, U64, U64),
    ("000b2bd0", "pool_allocate", U64, U64, U32, U8, U32),
    ("000b2f40", "pool_release", U8, U64, U64, U32, U8, U32),
    ("000b3080", "pool_type", U32, U32),
    ("000b3bb0", "memory_sizes_default", None, P),
    ("000b3e10", "memory_sizes_fixed", U8),
    ("000b3e20", "memory_sizes_get", None, P),
    ("000b3f00", "memory_ready", U8),
    ("000b4280", "pool_find_block", P, U16),
    ("000b42b0", "pool_three_state", None, P, P, P, P),
    ("000b4600", "memory_counters_reset", None),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
TABLE, SIZES, POOLS = 0x1ad5000, 0x1af9ce8, 0x1af9d68
MASK = 2**64 - 1


def compare(t):
    rng = random.Random(0xb2bd0)
    mem = t.mem
    out = C.create_string_buffer(256)
    dst = C.addressof(out)
    t.watch(dst, len(out))
    t.globals(SIZES, 0xc00)
    t.globals(TABLE, 0x1000)

    def put(va, fmt, *values):
        struct.pack_into("<" + fmt, mem.view, va, *values)

    def commit(ptr, count, high):
        va = ptr - mem.addr
        low, top, limit, base = struct.unpack_from("<4Q", mem.view, va)
        t.log.append(("commit", low, top, limit))
        if len(t.log) > 12:
            raise AssertionError("unexpected retry loop")
        if not count or mode == 0 or low + top + count > limit:
            return 0
        if high:
            # Vary the advance for a non-exact mapping without leaving the reservation.
            change = count
            if mode == 2 and count > 1:
                change -= 1
            elif mode == 3 and low + top + count < limit:
                change += 1
            put(va + 8, "Q", top + change)
            return base + limit - top - change
        put(va, "Q", low + count)
        return base + low

    # Clearing the returned allocation is a separate callee. The synthetic pool addresses
    # are never dereferenced; compare every destination, byte and length passed to memset.
    t.stub(0xb4630, U64, [P, U64, U8], commit)
    t.stub(0x12aa980, U64, [U64, U32, U64], lambda address, *_: address)
    put(TABLE, "3QH", 0x100, 0x900 - 8, 0x140, 4)

    for i in range(256):
        mem[SIZES:SIZES + 0xc00] = rng.randbytes(0xc00)
        out.raw = rng.randbytes(len(out))
        t.check("memory_sizes_default", dst)
        t.check("memory_sizes_get", dst)
        t.check("memory_sizes_fixed")
        t.check("memory_ready")
        t.check("memory_counters_reset")
        t.check("pool_type", i % 5)
        t.check("pool_find_block", rng.choice((0, 1, 3, 4, 5, 0xffff)))
        t.check("pool_three_state", dst, dst + 8, dst + 16, dst if i % 2 else dst + 24)

    for i in range(4096):
        index = rng.choice((0, 1, 2, 3, 4, 6))
        pool = POOLS + (0 if index == 6 else index) * 0x70
        mode = i % 4
        fixed = rng.randrange(2)
        top = rng.choice((0, 1, 0xff))
        category = rng.randrange(32)
        base = 0 if i % 23 == 0 else 0x100000000 + (i << 20)
        limit = rng.choice((0x10000, 0x30000, 0x40000))
        lo = rng.randrange(limit // 0x10000 + 1) << 16
        hi = rng.randrange((limit - lo) // 0x10000 + 1) << 16
        committed = lo + hi
        low, high = rng.randrange(lo + 1), rng.randrange(hi + 1)
        n = rng.choice((0, 1, 128, 65535, 65536, 65537, limit, lo - low, hi - high, rng.randrange(limit)))
        if i == 0:
            # 80 bytes fit before the pool-2 special case consumes the 64-byte high gap.
            base, pool, index = 0x100000000, POOLS + 2 * 0x70, 2
            lo, hi, limit, committed = 0x10000, 0x10000, 0x20000, 0x20000
            low, high, n, top, fixed = lo - 32, hi - 64, 80, 1, 1
        put(SIZES, "B", fixed)
        put(pool, "5Q", base, lo, hi, limit, base)
        put(pool + 0x38, "4Q", committed, low, high, 0)
        put(pool + 0x58, "BB", rng.randrange(2), 0)
        saved = t.snapshot()
        ptr = t.check("pool_allocate", n, category, top, index)
        if i == 0 and ptr != base + low - 48:
            raise AssertionError("unexpected pool 2 overlap result")
        t.restore(saved)
        extra = rng.choice((0, 1, 65536, limit, 2**63))
        t.check("pool_extend", index,
                base + low - n + (i % 2), n, extra)
        t.restore(saved)

        address = base + ((limit if fixed else committed) - high if top else low - n)
        address = (address + rng.choice((0, 0, 1))) & MASK
        put(0x1afa150, "B", rng.choice((0, 1, 2)))
        put(pool + 0x64, "H", rng.choice((0, 1, 0xffff)))
        for j in range(3):
            put(TABLE + 0x100 + j * 0x140 + 0x30, "Q", (address + rng.choice((0, 128, 1024))) & MASK)
            put(TABLE + 0x900 + j * 4, "H", rng.choice((2, 0xffff)))
        t.check("pool_release", address, n, category, top, index)


def main(eboot):
    run(eboot, "memory_pool.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
