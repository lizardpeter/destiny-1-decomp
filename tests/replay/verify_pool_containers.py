"""Exercise reservation outcomes, teardown and table dispatch for the manager's containers."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("000b0730", "pool_make_slots", U16, U32, U64, U32, U32, P),
    ("000b0850", "pool_destroy_slots", U8, U16),
    ("000b0c70", "pool_make_heap", U16, U32, U64, U32, P),
    ("000b0d70", "pool_destroy_heap", U8, U16),
    ("000b20e0", "pool_make_index_heap", U16, U32, U64, U32, P),
    ("000b23c0", "pool_destroy_index_heap", U8, U16),
    ("000b2400", "pool_destroy_region_heap", U8, U16),
    ("000b27c0", "pool_make_indexed_slots", U16, U32, U64, U32, U32, P),
    ("000b30a0", "pool_take_reserved", U16, U32),
    ("000b3430", "pool_take_record", U16, U32, P),
    ("000b34f0", "pool_release_block", U8, U32),
    ("000b35b0", "pool_release_record", U8, U64, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
TABLE = 0x1ad5000


def compare(t):
    mem = t.mem
    rng = random.Random(0xb0730)
    guard = U64(0xdeadbeef)
    struct.pack_into("<Q", mem.view, 0x1a1f100, C.addressof(guard))
    t.globals(0x1a1f100, 8)
    t.globals(TABLE, 0x1000)
    t.globals(0x1af9cc0, 0x500)
    t.globals(0x15b5b4d, 0x40)
    buf = C.create_string_buffer(0x2100)
    base = C.addressof(buf)
    t.watch(base, len(buf))

    def reserve(access, n, category, out_index, out_block, name):
        # Stack addresses on either side need not be equal.
        t.log.append(("reserve", access, n, category, name))
        U16.from_address(out_index).value = index if have_slot else 0xffff
        P.from_address(out_block).value = slot if have_slot else None
        return base if have_base else None

    def setup(block, kind, access, address, n, category, parent, name):
        struct.pack_into("<Q", mem.view, block - mem.addr + 0x30, address)
        struct.pack_into("<Q", mem.view, block - mem.addr + 0x50, n)
        struct.pack_into("<I", mem.view, block - mem.addr + 0x74, access)

    def clear(p, b, n):
        if n <= len(buf) and p == base:
            C.memset(p, b, n)
        return p

    def slots(p, *_):
        t.log.append(("slots before init", C.string_at(p, 0x20)))
        C.memset(p, 0x23, 0x20)

    def usage(b, used):
        t.log.append(("ready", C.string_at(b, 0x88)))
        struct.pack_into("<Q", mem.view, b - mem.addr + 0x58, used)

    t.stub(0xb2a50, None, [])
    t.stub(0xb2a60, None, [])
    t.stub(0xb30d0, P, [U32, U64, U32, P, P, P], reserve, record=False)
    t.stub(0xaf390, None, [P, U32, U32, P, U64, U32, U16, P], setup)
    t.stub(0xaf380, None, [P])
    t.stub(0xaf410, U32, [P], lambda _: category)
    t.stub(0xaf4b0, None, [P, U64], usage)
    t.stub(0xaffc0, None, [P], lambda p: t.log.append(("index", C.string_at(p, 0xc8))))
    t.stub(0x76970, None, [P, U32, U32, U16, P, P, U64, U8], slots)
    t.stub(0x75860, None, [P])
    t.stub(0x12aa980, P, [P, U32, U64], clear)
    t.stub(0xb5940, P, [P, U64, U32], lambda *_: heap)
    t.stub(0xb6fa0, U64, [P], lambda _: measured)
    t.stub(0xb5b40, U64, [P], lambda _: 0)
    t.stub(0xb4750, None, [P], lambda p: C.memset(p, 0, 0x30))
    t.stub(0x76fa0, U16, [P, U8, P], lambda *_: node & 0xffff)
    t.stub(0x77010, U32, [P, U8, P], lambda *_: node)
    t.stub(0xb2f40, U8, [P, U64, U32, U8, U32], lambda *_: released)
    t.stub(0x77390, None, [P, P, P, U16])
    for va in (0x77290, 0x77310):
        t.stub(va, U32, [P, P, U64], lambda *_: node)

    for i in range(512):
        mem[TABLE:TABLE + 0x1000] = rng.randbytes(0x1000)
        stride = 0x140 if i % 2 else 0x180
        struct.pack_into("<QQQH", mem.view, TABLE, 0x80, 0xe00, stride, 8)
        # The assembly uses a mask for release, but the two table functions use memory.
        # Alternate the high flags independently to catch an accidental substitution.
        mem[0x15b5b4d:0x15b5b57] = bytes(rng.randrange(2) for _ in range(10))
        struct.pack_into("<10I", mem.view, 0x15b5b60, *(rng.randrange(5) for _ in range(10)))
        index = rng.randrange(8)
        slot = mem.addr + TABLE + 0x80 + stride * index
        access = i % 13 if i < 500 else 0xffffffff
        struct.pack_into("<I", mem.view, slot - mem.addr + 0x74, access)
        have_slot, have_base = i % 4 != 1, i % 4 != 2
        heap = None if i % 5 == 0 else base + 0x20
        measured = rng.getrandbits(64)
        released = rng.randrange(2)
        count = rng.choice((0, 1, 33, 65535, 65537, rng.getrandbits(32)))
        size = rng.choice((0, 1, 127, 128, 129, 4096, rng.getrandbits(64)))
        category = rng.randrange(50)
        node = rng.choice((0xffff, 0, rng.getrandbits(32)))
        chain = base + 0x2000 if rng.randrange(2) else None
        buf.raw = rng.randbytes(len(buf))
        for name in ("pool_make_slots", "pool_make_indexed_slots"):
            t.check(name, access, size, count, category, base + 0x2080)
        for name in ("pool_make_heap", "pool_make_index_heap"):
            t.check(name, access, size, category, base + 0x2080)
        for name in ("pool_destroy_slots", "pool_destroy_heap", "pool_destroy_index_heap", "pool_destroy_region_heap"):
            t.check(name, index)
        t.check("pool_take_reserved", access)
        t.check("pool_take_record", access, chain)
        t.check("pool_release_block", index)
        t.check("pool_release_record", index, chain)


def main(eboot):
    run(eboot, "pool_containers.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
