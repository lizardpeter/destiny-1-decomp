"""Exercise all seven container types, out-of-range values and the complete access switch.

Use the switch tables in the supplied executable without replacing their entries.
"""
import ctypes as C
import random

from memory_calls import P, U8, U32, U64, run

SPECS = [
    ("00073850", "grouped_storage_bind", None, P, P),
    ("00073880", "grouped_storage_reset", None, P),
    ("000af120", "pool_record_size", U64, P),
    ("000af130", "pool_record_direct_used", U64, P),
    ("000af170", "pool_groups_attach", None, P, P),
    ("000af1a0", "pool_groups_detach", None, P),
    ("000af1e0", "pool_groups_reset", None, P),
    ("000affc0", "pool_container_reset", None, P),
    ("000b0020", "pool_container_used", U64, P),
    ("000b0070", "pool_container_move", U8, P, P),
    ("000b00c0", "pool_container_compact", U64, P),
    ("000b0130", "pool_container_dump", None, P, U8, P),
    ("000b01b0", "pool_container_attach", None, P, P),
    ("000b0200", "pool_container_detach", None, P),
    ("000b0250", "pool_container_matches", U8, P, P),
    ("000b2a70", "pool_access_location", None, U32, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0xb0020)
    buf = C.create_string_buffer(0x3000)
    base = C.addressof(buf)
    record, other, desc, data = (base + n for n in (16, 0x160, 0x2c0, 0x400))
    groups = record + 0x80
    t.watch(base, len(buf))

    def attach(block, source):
        C.memmove(block + 0x30, source, 32)
        return P.from_address(source).value

    def fill(ptr, value, n):
        if not base <= ptr <= base + len(buf) - n:
            raise AssertionError(("fill", ptr, n))
        return C.memset(ptr, value, n)

    t.stub(0x12aa980, P, [P, U32, U64], fill)
    t.stub(0xaf560, P, [P, P], attach)
    t.stub(0xaf580, None, [P], lambda b: C.memset(b + 0x30, 0, 32))
    t.stub(0xb26b0, P, [P, P], attach)
    t.stub(0xb26e0, None, [P])
    for fn in (0xabe00, 0xb06b0, 0xb0a30, 0xb1850):
        t.stub(fn, None, [P])
    t.stub(0xaf4d0, U64, [P], lambda _: usage)
    t.stub(0xaf430, U8, [P, P], lambda *_: result)
    t.stub(0xaf5b0, U8, [P, P], lambda *_: result)
    t.stub(0xb1bb0, U64, [P], lambda _: compacted)
    for fn in (0xaf380, 0xb1e00):
        t.stub(fn, None, [P, U8, P])

    for i in range(512):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        kind = (i % 9) if i % 11 else rng.getrandbits(32)
        result = (i // 9) & 1
        usage, compacted = rng.getrandbits(64), rng.getrandbits(64)
        U32.from_address(record + 0x6c).value = kind
        U32.from_address(other + 0x6c).value = kind + ((i // 18) % 3 == 0)
        P.from_address(desc).value = data
        U64.from_address(groups + 0x50).value = rng.choice([64, 65, 127, 128, 192, 256])
        U64.from_address(groups + 0x58).value = rng.choice([1, 2, 4, 8, 16, 32])
        t.check("grouped_storage_bind", groups, None)
        t.check("grouped_storage_bind", groups, data)
        t.check("grouped_storage_reset", groups)
        t.check("pool_record_size", record)
        t.check("pool_record_direct_used", record)
        t.check("pool_groups_detach", record)
        t.check("pool_groups_attach", record, desc)
        t.check("pool_groups_reset", record)
        t.check("pool_container_reset", record)
        t.check("pool_container_used", record)
        t.check("pool_container_move", record, data)
        t.check("pool_container_compact", record)
        t.check("pool_container_dump", record, rng.randrange(256), other)
        t.check("pool_container_attach", record, desc)
        t.check("pool_container_detach", record)
        t.check("pool_container_matches", record, other)
        t.check("pool_access_location", i % 13 if i & 1 else rng.getrandbits(32), other, other + 5)

    # B0344: with 65 entries, the last next-link goes in entry 1, not 64.
    U64.from_address(groups + 0x50).value = 65
    U64.from_address(groups + 0x58).value = 16
    t.check("grouped_storage_bind", groups, data)
    t.check("grouped_storage_reset", groups)
    assert U64.from_address(data + 24).value == 0xffffffffffffffff
    assert U64.from_address(data + 64 * 16 + 8).value == 128


def main(eboot):
    run(eboot, "pool_dispatch.cpp", SPECS, compare)
