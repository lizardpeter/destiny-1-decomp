"""Compare block accounting, overlap-safe relocation, snapshots and high-chain compaction."""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("000af380", "pool_record_destroy", None, P),
    ("000af390", "pool_record_init", P, P, U32, U32, P, U64, U32, U16, P),
    ("000af410", "pool_record_category", U32, P),
    ("000af420", "pool_record_category_name", P, P),
    ("000af430", "pool_record_move", U8, P, P),
    ("000af4b0", "pool_record_set_used", U64, P, U64),
    ("000af4d0", "pool_record_used", U64, P),
    ("000af510", "pool_record_peak", U64, P),
    ("000af560", "pool_record_attach", P, P, P),
    ("000af580", "pool_record_detach", None, P),
    ("000af5b0", "pool_record_matches", U8, P, P),
    ("000b3660", "pool_snapshot_save", None, P),
    ("000b36c0", "pool_snapshot_restore", None, P),
    ("000b3790", "pool_snapshot_matches", U8, P),
    ("000b3f20", "pool_sort_chain", None, P),
    ("000b4030", "pool_tidy_high", U8, U32),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
TABLE, POOLS, CONFIG = 0x1ad5000, 0x1af9d68, 0x1af9ce8
END = 0xffff


def put(p, fmt, *args):
    data = struct.pack("<" + fmt, *args)
    C.memmove(p, data, len(data))


def records(t, rng):
    buf = C.create_string_buffer(0x900)
    base = C.addressof(buf)
    a, b, owner, slots, bitmap, storage = [base + n for n in (0, 0x140, 0x300, 0x340, 0x380, 0x500)]
    t.watch(base, len(buf))

    def on_move(dest, old, index):
        t.log.append(("relocated", dest, old, index, P.from_address(a + 0x30).value, C.string_at(dest, 16)))

    moved = C.CFUNCTYPE(None, P, P, U16)(on_move)
    t.stub(0x65030, P, [P, P, U64], C.memmove)
    t.stub(0xb5640, P, [U32], lambda tag: base + (tag & 255))
    t.stub(0x12aaab0, P, [P, P, U64], C.memmove)
    t.stub(0x70c30, P, [U16], lambda _: owner)
    t.stub(0x64ef0, U32, [P, P, U64], lambda x, y, n: C.string_at(x, n) != C.string_at(y, n))

    for i in range(512):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        put(owner, "Q", slots)
        put(slots + 8, "Q", bitmap)
        index = END if i % 3 == 0 else rng.randrange(END)
        n = rng.randrange(257)
        t.check("pool_record_init", a, rng.randrange(7), i, storage, n, rng.getrandbits(32), index, b)
        t.check("pool_record_category", a)
        t.check("pool_record_category_name", a)
        if i & 1:
            put(a + 0x40, "Q", C.cast(moved, P).value)
        t.check("pool_record_move", a, storage + rng.choice([-8, 0, 7, 128]))
        put(a + 0x60, "Q", rng.getrandbits(64))
        t.check("pool_record_set_used", a, rng.getrandbits(64))
        t.check("pool_record_used", a)
        t.check("pool_record_peak", a)
        C.memmove(b, a, 0x140)
        byte = b + rng.choice([0, 47, 48, 0x50, 0x58, 0x6c, 0x70, 0x74, 0x78, 0x79])
        U8.from_address(byte).value ^= 0xff
        t.check("pool_record_matches", a, b)
        t.check("pool_record_attach", a, storage)
        t.check("pool_record_detach", a)
        t.check("pool_record_destroy", a)


def snapshots(t, rng):
    size = 0x140 * 0x91
    buf = C.create_string_buffer(size + 32)
    out = C.addressof(buf) + 16
    table = t.mem.addr + TABLE
    retained = table + 0x1000
    t.regions.clear()
    t.globals(TABLE, 0x1000 + size + 32)
    t.watch(out - 16, len(buf))

    def attach(block, saved):
        t.log.append(("attach", block, C.string_at(saved, 32)))
        C.memmove(block + 0x30, saved, 32)

    def matches(a, b):
        return U32.from_address(a + 0x74).value == U32.from_address(b + 0x74).value

    t.stub(0x12aa7c0, P, [P, P, U64], C.memmove)
    t.stub(0xb0200, None, [P], lambda b: C.memset(b + 0x30, 0, 32))
    t.stub(0xb01b0, None, [P, P], attach, record=False)
    t.stub(0xb0250, U8, [P, P], matches)
    for i in range(64):
        stride = rng.choice([0x140, 0x130, 0x150])
        put(table, "QQQ", (0x1000 - 0x140 * stride) & ((1 << 64) - 1), 0, stride)
        C.memmove(retained, rng.randbytes(size), size)
        for j in range(0x91):
            put(retained + 0x140 * j + 0x74, "I", rng.randrange(3))
        t.check("pool_snapshot_save", out)
        t.check("pool_snapshot_matches", out)
        p = out + 0x140 * rng.choice([0, 72, 144]) + 0x74
        U32.from_address(p).value ^= 7
        t.check("pool_snapshot_matches", out)
        C.memset(out + 0x140 * (i % 0x91), 0x52, 0x140)
        t.check("pool_snapshot_restore", out)


def chains(t, rng):
    table = t.mem.addr + TABLE
    links = table + 0x3000
    pool = t.mem.addr + POOLS + 0x70
    chain = pool + 0x64
    t.regions.clear()
    t.globals(TABLE, 0x3200)
    t.globals(CONFIG, 0x300)
    put(table, "QQQ", 0x30, 0x3000 - 8, 0x140)

    def record(i):
        return table + 0x30 + 0x140 * i

    def install(c, items):
        put(c, "HHI", items[0] if items else END, items[-1] if items else END, len(items))
        for j, item in enumerate(items):
            put(links + 4 * item, "HH", items[j + 1] if j + 1 < len(items) else END, items[j - 1] if j else END)

    def read(c):
        result = []
        head = U16.from_address(c).value
        while head != END:
            if head in result or head >= 30:
                raise AssertionError(("chain", result, head))
            result.append(head)
            head = U16.from_address(links + head * 4).value
        return result

    def transfer(tab, src, dst, item, before=END):
        incoming, outgoing = read(src), read(dst)
        t.log.append(("insert", tab, src, item, before, tuple(incoming), tuple(outgoing)))
        incoming.remove(item)
        outgoing.insert(outgoing.index(before) if before != END else len(outgoing), item)
        install(src, incoming)
        install(dst, outgoing)

    def move(b, p):
        if b == reject:
            return 0
        put(b + 0x30, "Q", p)
        return 1

    t.stub(0x77410, None, [P, P, P, U16], transfer, record=False)
    t.stub(0x77490, None, [P, P, P, U16, U16], transfer, record=False)
    t.stub(0xb0070, U8, [P, P], move)
    t.stub(0x6f820, None, [])
    for i in range(512):
        order = rng.sample(range(30), rng.randrange(16))
        install(chain, order)
        for item in order:
            put(record(item) + 0x30, "Q", table + 0x5000 + rng.randrange(8) * 64)
            put(record(item) + 0x50, "Q", rng.randrange(128))
        reject = record(order[0]) if order and i % 3 == 0 else None
        put(pool, "Q", table + 0x4000)
        put(pool + 0x18, "Q", 0x5000)
        put(pool + 0x38, "Q", 0 if i % 11 == 0 else 0x4800)
        put(t.mem.addr + CONFIG, "B", i & 1)
        t.check("pool_sort_chain", chain)
        # The sorted head can differ for equal base addresses. Reset to exercise
        # the full sort again, including rejected relocations (B0336).
        install(chain, order)
        t.check("pool_tidy_high", 1)


def compare(t):
    rng = random.Random(0xaf390)
    guard = U64(rng.getrandbits(64))
    struct.pack_into("<Q", t.mem.view, 0x1a1f100, C.addressof(guard))
    records(t, rng)
    snapshots(t, rng)
    chains(t, rng)


def main(eboot):
    run(eboot, "pool_records.cpp", SPECS, compare)
