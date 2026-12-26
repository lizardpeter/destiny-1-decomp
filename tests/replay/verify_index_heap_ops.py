"""Replay the full index-heap list and relocation logic including overlap and retries.

All original in-unit calls stay intact. Stand-ins log both the callback arguments
and relevant intermediate bytes around writes. Invalid links are reported through
a returning handler, so the deliberate no-handler fault is not exercised.
"""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U32, U64, run

SPECS = [
    ("000b0f60", "index_heap_link", None, P, U64, U64, P, U64),
    ("000b10f0", "index_heap_unlink", None, P, U64),
    ("000b1300", "index_heap_allocate", U64, P, U64, U64, U32, U32),
    ("000b1700", "index_heap_pack_one", P, P, P),
    ("000b1850", "index_heap_reset", None, P),
    ("000b18f0", "index_heap_alloc", U64, P, U64),
    ("000b1900", "index_heap_alloc_tagged", U64, P, U64, U32),
    ("000b1920", "index_heap_alloc_tagged_ex", U64, P, U64, U64, U32),
    ("000b1930", "index_heap_alloc_category", U64, P, U64, U64, U32),
    ("000b1950", "index_heap_free", None, P, U64),
    ("000b1b60", "index_heap_tail_room", U64, P),
    ("000b1ba0", "index_heap_constant_32", U64),
    ("000b1bb0", "index_heap_pack_all", U64, P),
    ("000b1c00", "index_heap_pack", U64, P, C.c_int32, C.c_int64),
    ("000b1e00", "index_heap_dump", None, P, U8, P),
    ("000b1fb0", "index_heap_set_description_callback", None, P, P),
    ("000b5640", "allocation_category_name", P, U32),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0xb1300)
    buf = C.create_string_buffer(0x1000)
    base = C.addressof(buf)
    heap, arena, writer = base + 16, base + 0x200, base + 0x160
    t.watch(base, len(buf))
    guard = U64(rng.getrandbits(64))
    struct.pack_into("<Q", t.mem.view, 0x1a1f100, C.addressof(guard))
    struct.pack_into("<Q", t.mem.view, 0x1ad4f48, 0)
    for j in range(256):
        struct.pack_into("<Q", t.mem.view, 0x19052b8 + 16 * j, base + 0x800 + j)

    def state():
        return C.string_at(heap + 0x50, 24), C.string_at(heap + 0x80, 72)

    def address(fn):
        return C.cast(fn, P).value

    def on_write(phase):
        return C.CFUNCTYPE(None, P, U64)(
            lambda p, n: t.log.append((phase, p, n, C.string_at(p, n), state())))

    def move(dest, src, n):
        if not (arena <= dest < src <= base + len(buf) - n):
            raise AssertionError(("move", dest, src, n))
        return C.memmove(dest, src, n)

    def describe(p, category, name):
        t.log.append(("describe", p, U32.from_address(category).value, P.from_address(name).value))
        U32.from_address(category).value = (p - arena) & 255
        if p & 0x20:
            P.from_address(name).value = p

    def compact(h):
        # Supply a deterministic new tail bound for the post-compaction retry.
        if reclaimed:
            U64.from_address(h + 0x50).value += 0x100
        return 0

    before, after = on_write("before"), on_write("after")
    moved = C.CFUNCTYPE(None, U32, U64, U64, U64)(lambda *a: t.log.append(("moved", a, state())))
    grown = C.CFUNCTYPE(None, P, U64)(lambda *a: t.log.append(("grown", a, state())))
    report = C.CFUNCTYPE(None, U32, P)(lambda *a: t.log.append(("report", a, state())))
    get_name = C.CFUNCTYPE(None, P, P, P)(describe)
    output = C.CFUNCTYPE(None, P, P, P, U32, P, P, P, U32)(lambda *a: t.log.append(("line", a)))
    struct.pack_into("<Q", t.mem.view, 0x1a231f0, address(report))
    t.stub(0x12aaab0, P, [P, P, U64], move)
    t.stub(0xb4630, U64, [P, U64, U8], lambda *_: commit)
    t.stub(0xb00c0, U64, [P], compact)
    t.stub(0x697a0, U32, [], lambda: 0xcdefaced)
    t.stub(0xdcf10, U32, [], lambda: 0x42ab7e88)
    t.stub(0xaf420, P, [P], lambda _: base + 0x690)

    def put(at, fmt, *values):
        struct.pack_into("<" + fmt, buf, at - base, *values)

    def restore():
        C.memmove(base, initial, len(buf))

    for i in range(512):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        put(writer, "Q", writer + 8)
        put(writer + 24, "Q", address(output))
        put(heap + 0x30, "QQ", arena, address(moved) if i % 4 else 0)
        wide = rng.choice([0, 1, 2, 255])
        width = 64 if wide else 32
        count = rng.randrange(1, 9)
        nodes, end, used = [], 16, 16
        for j in range(count):
            pos = end + rng.choice([0, 0, 16, 32, 96, 160])
            size = width + rng.choice([0, 16, 64, 80])
            nodes.append((pos, size))
            end, used = pos + size, used + size
        for j, (pos, size) in enumerate(nodes):
            put(arena + pos, "II", size | (rng.randrange(16) << 28), rng.getrandbits(32))
            put(arena + pos + 16, "QQ", nodes[j + 1][0] if j + 1 < count else 0, nodes[j - 1][0] if j else 0)
            if wide and j % 2:
                put(arena + pos + 32, "Q", 0)
        head, tail = nodes[0][0], nodes[-1][0]
        selected, block_size = rng.choice(nodes)
        reserved = rng.randrange(64)
        room = end + reserved + rng.choice([0, 16, 64, 512])
        put(heap + 0x50, "QQQ", room, used, rng.getrandbits(64))
        put(heap + 0x80, "QQQQ", head, tail, rng.choice([0, head, selected]), rng.choice([0, head, selected]))
        put(heap + 0xa0, "Q", rng.choice([0, room]))
        put(heap + 0xb8, "Q", reserved)
        put(heap + 0xc4, "BBBB", wide, i & 1, (i >> 1) & 1, (i >> 2) & 1)
        put(heap + 0xc8, "QQQQ", address(before) if i % 3 else 0, address(after) if i % 5 else 0,
            address(grown) if i % 7 else 0, 0)
        put(heap + 0xe8, "QQQ", 65536, 0, rng.choice([65536, 131072, 196608]))
        reclaimed, commit = i % 5 == 2, 0 if i % 3 else arena
        initial = bytes(buf)

        t.check("index_heap_tail_room", heap)
        t.check("index_heap_constant_32")
        t.check("allocation_category_name", i % 256)
        t.check("index_heap_dump", heap, 1, writer)
        t.check("index_heap_set_description_callback", heap, address(get_name))
        t.check("index_heap_dump", heap, rng.choice([0, 1, 1, 2]), writer if i % 9 else None)
        restore()
        # Both cursors, the head and tail, and mismatched back-links.
        if i % 3 == 0:
            j = nodes.index((selected, block_size))
            put(arena + nodes[j - 1][0] + 16 if j else heap + 0x80, "Q", 0)
            put(arena + nodes[j + 1][0] + 24 if j + 1 < count else heap + 0x88, "Q", 0)
        t.check("index_heap_unlink", heap, selected)
        restore()
        if i % 11 == 0:
            put(heap + 0x58, "Q", 0)
        t.check("index_heap_free", heap, selected + width)
        restore()
        t.check("index_heap_pack_one", heap, arena + selected)
        restore()
        t.check("index_heap_pack", heap, rng.choice([-2, -1, 0, 1, 2, 8]), rng.choice([-2, -1, 0, 1, 64, 512]))
        # Only resume an unfinished pass. B0328 can leave an obsolete hint after a finished one.
        if U64.from_address(heap + 0x90).value:
            t.check("index_heap_pack", heap, -1, -1)
        restore()
        t.check("index_heap_pack_all", heap)
        restore()
        left, right = rng.choice([(0, 0), (head, 0), (0, head), (head, tail)])
        t.check("index_heap_link", heap, left, right, arena + end, rng.getrandbits(64))

        n = rng.choice([0, 1, 15, 16, 17, 47, 64, 128, 4096, 65536])
        tag, arg = rng.getrandbits(32), rng.getrandbits(64)
        for fn, args in [
            ("allocate", (arg, tag, tag >> 8)), ("alloc", ()), ("alloc_tagged", (tag,)),
            ("alloc_tagged_ex", (arg, tag)), ("alloc_category", (arg, tag)),
        ]:
            restore()
            if i % 13 == 0:
                put(heap + 0x58, "Q", room)
            t.check("index_heap_" + fn, heap, n, *args)
        restore()
        t.check("index_heap_reset", heap)
        t.check("index_heap_tail_room", heap)
        t.check("index_heap_allocate", heap, 32, 0, tag, 0)

    # B0328: the second block moves from 288 to 256. Stop before interpreting
    # the stale hint as a header. It now points into the relocated payload.
    put(heap + 0x80, "QQQQ", 112, 288, 288, 288)
    put(heap + 0x58, "Q", 224)
    put(arena + 112, "IIQQQ", 144, 1, 0, 288, 0)
    put(arena + 288, "IIQQQ", 64, 2, 0, 0, 112)
    t.check("index_heap_pack", heap, -1, -1)
    assert U64.from_address(heap + 0x88).value == 256
    assert U64.from_address(heap + 0x98).value == 288

    # B0327: grow by exactly one page for a one-page payload. Its header
    # cannot also fit, but the successful page commit remains charged.
    t.check("index_heap_reset", heap)
    put(heap + 0x50, "Q", 16)
    put(heap + 0xc4, "BBBB", 0, 0, 1, 1)
    put(heap + 0xe8, "QQQ", 0, 0, 0x20000)
    commit = arena
    assert t.check("index_heap_allocate", heap, 65536, 0, 1, 0) == 0
    assert U64.from_address(heap + 0x50).value == 65552


def main(eboot):
    run(eboot, "index_heap_ops.cpp", SPECS, compare)
