"""Compare the reservation path and its type-zero callers, including gap reuse and rollback."""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("000af600", "pool_alloc_plain", P, U16, U32, U64, U32, P, P),
    ("000af710", "pool_alloc_plain_unlocked", P, U16, U32, U64, U32, P, P),
    ("000af810", "pool_alloc_empty", U32, U32, U32, P, P),
    ("000af8f0", "pool_free_plain", U8, U16),
    ("000b30d0", "pool_reserve_container", P, U32, U64, U32, P, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
TABLE, CONFIG, POOLS = 0x1ad5000, 0x1af9ce8, 0x1af9d68


def compare(t):
    rng = random.Random(0xaf600)
    mem = t.mem
    guard = U64(0x6689)
    struct.pack_into("<Q", mem.view, 0x1a1f100, C.addressof(guard))
    t.globals(TABLE, 0x2400)
    t.globals(CONFIG, 0x600)
    t.globals(0x15b5b60, 40)
    table = mem.addr + TABLE
    name, index_out, record_out = table + 0x2010, table + 0x2080, table + 0x2090
    handler = C.CFUNCTYPE(None, U32, P, P, P, U64)(lambda *args: t.log.append(("oom", args)))
    struct.pack_into("<Q", mem.view, 0x1a231f0, C.cast(handler, P).value)

    def allocate(n, category, high, which):
        U8.from_address(mem.addr + POOLS + which * 0x70 + 0x58).value ^= 1
        return address

    def take(access, chain):
        t.log.append(("linear", U8.from_address(p + 0x58).value))
        count = sum(va == 0xb3430 for va, _ in t.log)
        return index if count == 1 else retry_index

    def init(b, kind, access, ptr, size, category, owner, txt):
        U32.from_address(b + 0x6c).value = kind
        U64.from_address(b + 0x30).value = ptr
        U64.from_address(b + 0x50).value = size
        return b

    t.stub(0x65030, P, [P, P, U64], C.memmove)
    t.stub(0xb2a50, U32, [], lambda: 0)
    t.stub(0xb2a60, U32, [], lambda: 0x8def0123)
    t.stub(0xb30a0, U16, [U32], lambda _: index)
    t.stub(0xb34f0, U8, [U32], lambda _: released)
    t.stub(0xb2bd0, U64, [U64, U32, U8, U32], allocate)
    t.stub(0xb2f40, U8, [U64, U64, U32, U8, U32], lambda *_: released)
    t.stub(0xb3430, U16, [U32, P], take)
    t.stub(0x77410, None, [P, P, P, U16])
    t.stub(0x77490, None, [P, P, P, U16, U16])
    t.stub(0xaf390, P, [P, U32, U32, P, U64, U32, U16, P], init)
    t.stub(0xc22b0, None, [U32])

    for i in range(1024):
        mem[TABLE:TABLE + 0x2400] = rng.randbytes(0x2400)
        mem[CONFIG:CONFIG + 0x600] = rng.randbytes(0x600)
        struct.pack_into("<QQQ", mem.view, TABLE, 0x30, 0x1c00 - 8, 0x140)
        access = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 10, 10, 11, 0xffffffff])
        pool = rng.choice([0, 1, 1, 1, 2, 3, 4]) if 1 <= access <= 10 else 0
        struct.pack_into("<10I", mem.view, 0x15b5b60, *([pool] * 10))
        p = mem.addr + POOLS + pool * 0x70
        U8.from_address(mem.addr + CONFIG).value = i & 1
        U64.from_address(p).value = table
        U64.from_address(p + 0x18).value = 0x880
        U64.from_address(p + 0x38).value = 0 if i % 7 == 0 else 0x800
        U8.from_address(p + 0x58).value = i % 2
        count = rng.randrange(1, 6) if i % 8 else 0
        U16.from_address(p + 0x66).value = count or 0xffff
        for j in range(1, count + 1):
            off = TABLE + 0x30 + j * 0x140
            struct.pack_into("<Q", mem.view, off + 0x30, table + 0x100 * j)
            struct.pack_into("<Q", mem.view, off + 0x50, rng.choice([32, 160, 256, 512, 1024]))
            struct.pack_into("<HH", mem.view, TABLE + 0x1c00 + j * 4, j + 1 if j < count else 0xffff,
                             j - 1 if j > 1 else 0xffff)
        index = 0xffff if i % 3 == 0 else 9
        retry_index = 0xffff if i % 4 == 0 else 10
        address = table + 0x2200 if i % 5 else 0
        owner = rng.choice([0xffff, 0, 22, 0x8012])
        n = rng.choice([0, 1, 32, 96, 127, 128, 129, 512, 4096, rng.getrandbits(64)])
        category, released = rng.randrange(53), i & 1
        result = t.check("pool_reserve_container", access, n, category, index_out, record_out, name)
        if any(va == 0xb2f40 for va, _ in t.log):
            # B0338: table exhaustion triggers a release but preserves the returned address.
            assert result == address and not P.from_address(record_out).value
        t.check("pool_alloc_plain", owner, access, n, category, name, index_out)
        t.check("pool_alloc_plain_unlocked", owner, access, n, category, name, index_out)
        t.check("pool_alloc_empty", access, category, name, index_out)
        t.check("pool_free_plain", index)

    # Last high block ends at the ceiling. Exercise equality at a 128-byte
    # interior gap, one byte either side and a failed first record lookup.
    access, pool, category = 10, 1, 23
    p = mem.addr + POOLS + 0x70
    struct.pack_into("<I", mem.view, 0x15b5b60 + 9 * 4, pool)
    U8.from_address(mem.addr + CONFIG).value = 0
    U64.from_address(p).value = table
    U64.from_address(p + 0x38).value = 0x800
    U16.from_address(p + 0x66).value = 2
    for j, pos, size in [(1, 0x100, 128), (2, 0x200, 0x600)]:
        off = TABLE + 0x30 + 0x140 * j
        struct.pack_into("<Q", mem.view, off + 0x30, table + pos)
        struct.pack_into("<Q", mem.view, off + 0x50, size)
        struct.pack_into("<HH", mem.view, TABLE + 0x1c00 + j * 4, 2 if j == 1 else 0xffff, 1 if j == 2 else 0xffff)
    address, retry_index = table + 0x2200, 10
    for index, n in [(9, 127), (9, 128), (9, 129), (0xffff, 128)]:
        result = t.check("pool_reserve_container", access, n, category, index_out, record_out, name)
        assert result == (table + 0x180 if n <= 128 and index == 9 else address)


def main(eboot):
    run(eboot, "pool_reservation.cpp", SPECS, compare)
