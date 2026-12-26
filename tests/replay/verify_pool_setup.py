"""Compare both region setup paths, per-category charging, listener and slot writes."""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("000b21c0", "pool_make_region_heap", U16, U32, U64, U64, U32, P),
    ("000b26b0", "fixed_pool_attach", P, P, P),
    ("000b26e0", "fixed_pool_detach", None, P),
    ("000b3c30", "pool_setup", None, U32, U32, U64, U64, U8),
    ("000b4250", "memory_add_tidy_listener", U64, P),
    ("000b48f0", "pool_alloc_128", P, U64, U32),
    ("000b49b0", "pool_alloc_128_by_id", P, U64, U32),
    ("000b4a60", "pool_alloc_256_by_id", P, U64, U32),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
TABLE, CONFIG, POOLS, LISTENERS = 0x1ad5000, 0x1af9ce8, 0x1af9d68, 0x1afa158


def compare(t):
    rng = random.Random(0xb21c0)
    mem = t.mem
    guard = U64(rng.getrandbits(64))
    struct.pack_into("<Q", mem.view, 0x1a1f100, C.addressof(guard))
    t.globals(TABLE, 0x1000)
    t.globals(CONFIG, 0xc00)
    table = mem.addr + TABLE
    region = mem.addr + POOLS

    def map_access(access, which, top):
        t.log.append(("access", access))
        U32.from_address(which).value = pool
        U8.from_address(top).value = direction

    def target(ptr):
        return ptr - region if region <= ptr < region + 5 * 0x70 else "local"

    def reserve(kind, size, name, ptr):
        t.log.append(("reserve", kind, size, name, target(ptr)))
        C.memmove(ptr, seed, len(seed))
        U64.from_address(ptr + 0x18).value = reserved
        return reserved

    def commit(ptr, size, top):
        t.log.append(("commit", target(ptr), size, top, C.string_at(ptr, 0x30)))
        U64.from_address(ptr + 8 * top).value = size if address else 0
        return address

    def init(ptr, *_):
        U8.from_address(ptr + 0x68).value = 0

    def diagnostic(*args):
        t.log.append(("error", args))

    # The invalid-heap reporting path with no handler intentionally faults.
    setup_error = C.CFUNCTYPE(None, U32, P, P, P, U64)(diagnostic)
    heap_error = C.CFUNCTYPE(None, U32, P, P, U64)(diagnostic)
    alloc_error = C.CFUNCTYPE(None, U32, P, U64, U32)(diagnostic)

    def use(handler):
        struct.pack_into("<Q", mem.view, 0x1a231f0, C.cast(handler, P).value)

    def attach(block, desc):
        C.memmove(block + 0x30, desc, 32)

    t.stub(0xb2a50, None, [])
    t.stub(0xb2a60, None, [])
    t.stub(0xb2a70, None, [U32, P, P], map_access, record=False)
    t.stub(0xb3430, U16, [U32, P, P], lambda *_: index)
    t.stub(0xb3080, U32, [U32], lambda *_: kind)
    t.stub(0xb4780, U64, [U32, U64, P, P], reserve, record=False)
    t.stub(0xb4630, U64, [P, U64, U8], commit, record=False)
    t.stub(0xaf390, None, [P, U32, U32, U64, U64, U32, U16, P], init)
    t.stub(0xaffc0, None, [P], lambda p: t.log.append(("reset", C.string_at(p, 0x140))))
    t.stub(0xc22b0, None, [U32])
    t.stub(0xaf560, None, [P, P], attach)
    t.stub(0xaf580, None, [P], lambda p: C.memset(p + 0x30, 0, 32))
    for va in (0x1df0, 0x691b0, 0x59710):
        t.stub(va, U32, [], lambda: selector)
    t.stub(0xb2bd0, U64, [U64, U32, U8, U32], lambda *_: address)

    for i in range(1024):
        mem[TABLE:TABLE + 0x1000] = rng.randbytes(0x1000)
        mem[CONFIG:CONFIG + 0xc00] = rng.randbytes(0xc00)
        struct.pack_into("<QQQ", mem.view, TABLE, 0x30, 0x800, 0x140)
        index = rng.choice([0, 1, 2, 5, 0xffff])
        if i % 23 == 0 and index != 0xffff:
            struct.pack_into("<Q", mem.view, TABLE, (-table - index * 0x140) & ((1 << 64) - 1))
        seed = rng.randbytes(0x30)
        kind, pool, selector = rng.randrange(2), rng.randrange(5), rng.randrange(7)
        category, direction = rng.choice([0, 1, 7, 52]), i & 1
        initial = rng.choice([0, 1, 127, 128, 255, 256, 65537, rng.getrandbits(64)])
        size = rng.choice([0, initial, 0x20000, rng.getrandbits(64)])
        reserved = 0 if i % 7 == 0 else table + 0x900
        address = 0 if i % 5 == 0 else table + 0x980
        struct.pack_into("<B", mem.view, CONFIG, (i >> 1) & 1)
        use(setup_error)
        t.check("pool_setup", pool, kind, initial, size, direction)
        use(heap_error)
        t.check("pool_make_region_heap", rng.randrange(12), initial, size, category, table + 0x900)
        use(alloc_error)
        for fn in ("pool_alloc_128", "pool_alloc_128_by_id", "pool_alloc_256_by_id"):
            t.check(fn, initial, category)
        t.check("fixed_pool_attach", table + 0x30, table + 0xa00)
        t.check("fixed_pool_detach", table + 0x30)
        struct.pack_into("<i", mem.view, LISTENERS, i % 5)
        t.check("memory_add_tidy_listener", table + 0xf00)
        if i % 5 == 4:
            # B0333: the fifth slot lies at the start of the main BlockHeap.
            assert U64.from_address(mem.addr + 0x1afa180).value == table + 0xf00


def main(eboot):
    run(eboot, "pool_setup.cpp", SPECS, compare)
