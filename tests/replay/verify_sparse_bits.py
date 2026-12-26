"""Sparse bitsets: compare every byte in both pools and the enclosing object.

Invoke the real 16-bit pool helpers and hook only the external fill routine.
"""
import ctypes as C
import random
import struct
import sys

import replay

P, B, U8, U16, U32, U64 = C.c_void_p, C.c_bool, C.c_uint8, C.c_uint16, C.c_uint32, C.c_uint64
SPECS = [
    ("000e16c0", "bit_words_intersect", B, P, U32),
    ("000e16f0", "bit_words_subtract", B, P, U32),
    ("000e1720", "bit_words_reverse_subtract", B, P, U32),
    ("000e1750", "bit_words_union", B, P, U32),
    ("000e1780", "bit_words_xor", B, P, U32),
    ("000e17b0", "sparse_bits_detach", None),
    ("000e17f0", "sparse_bits_create", U16),
    ("000e1f40", "sparse_bits_trim", U32, U32),
    ("000e2030", "sparse_bits_clear", None, P),
    ("000e2080", "sparse_bits_destroy", None, P),
    ("000e2120", "sparse_bits_write", None, U32, U32, U8),
    ("000e2140", "sparse_chain_write", None, P, U32, U8),
    ("000e2280", "sparse_bits_test", B, U64, U32),
    ("000e2320", "sparse_bits_no_pages", B, U64),
    ("000e2340", "sparse_bits_population", U32, U64),
    ("000e2400", "sparse_bits_available", U32),
    ("000e2430", "sparse_bits_release_page", U32, P, U64),
    ("000e2db0", "sparse_bits_attach", None, P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
END = 0xffff


def compare(mem, lib):
    lib.container_entry.argtypes = [U64]
    lib.container_entry.restype = P
    pairs = {}
    for va, name, result, *args in SPECS:
        fn = lib.container_entry(int(va, 16))
        if not fn:
            raise AssertionError(name)
        pairs[name] = (mem.function(int(va, 16), result, P, *args), C.CFUNCTYPE(result, P, *args)(fn))
    fills = []

    @C.CFUNCTYPE(P, P, C.c_int, U64)
    def fill(address, value, length):
        fills.append((address, value, length))
        return C.memset(address, value, length)

    mem[0x12aa980:0x12aa98c] = b"\x48\xb8" + struct.pack("<Q", C.cast(fill, P).value) + b"\xff\xe0"
    rng = random.Random(0xe2140)
    calls = 0
    for trial in range(1024):
        buf = C.create_string_buffer(rng.randbytes(0x2800))
        root = C.addressof(buf)

        def check(name, *args):
            nonlocal calls
            calls += 1
            initial = bytes(buf)
            observed = []
            for fn in pairs[name]:
                C.memmove(buf, initial, len(initial))
                fills.clear()
                result = fn(*args)
                observed.append((result, bytes(buf), fills.copy()))
            C.memmove(buf, initial, len(initial))
            if observed[0] != observed[1]:
                raise AssertionError((name, trial, args, observed[0][0], observed[1][0]))

        # Source and destination can overlap in either direction, or exactly.
        count = rng.choice([0, 1, 2, 3, 8, 31, 32, 33, 63, 128, 256])
        other = root + 0x800 + rng.choice([-1024, -4, 0, 4, 1024])
        if trial % 7 == 0:
            C.memset(root, 0, len(buf))
        for _, name, *_ in SPECS[:5]:
            check(name, root + 0x800, other, count)

        def chain(offset, links, ids):
            struct.pack_into("<HHI", buf, offset, ids[0] if ids else END, ids[-1] if ids else END, len(ids))
            for j, item in enumerate(ids):
                struct.pack_into("<HH", buf, links + item * 4,
                                 ids[j + 1] if j + 1 < len(ids) else END, ids[j - 1] if j else END)

        def pool(header, data, links, stride, cap, free):
            struct.pack_into("<QQQHHHHH", buf, header, data - header, links - header - 8,
                             stride, cap, 0, cap, cap, cap - len(free))
            chain(header + 0x24, links, free)

        sets, pages = 0x40, 0x80
        set_data, page_data = 0x180, 0x200
        set_stride, page_stride = rng.choice([8, 16]), rng.choice([0x404, 0x410])
        struct.pack_into("<B7xQ", buf, 0, 1, root + sets)
        struct.pack_into("<Q", buf, 0x18, root + pages)
        sid = trial % 4
        struct.pack_into("<H", buf, 0x20, sid if trial % 5 else END)
        other_sets = [i for i in range(4) if i != sid]
        full = trial % 6 == 0
        pool(sets, set_data, 0x100, set_stride, 4, [] if full else other_sets)
        chain(0x10, 0x100, [sid] + (other_sets if full else []))

        order = rng.sample(range(8), 8)
        n = trial % 8
        live = order[:n]
        pool(pages, page_data, 0x120, page_stride, 8, order[n:])
        descriptor = set_data + sid * set_stride
        chain(descriptor, 0x120, live)
        bit = rng.choice([0, 1, 31, 32, 8191, 8192, 0x7fffffff, 0x80000000, 0xffffffff, rng.getrandbits(32)])
        key = (((bit >> 13) & (0x3fff if bit >> 31 else 0x3ff)) - 0x400) & 0xffff
        hit = rng.choice(live + [END])
        for j, page in enumerate(live):
            offset = page_data + page * page_stride
            struct.pack_into("<H", buf, offset + 0x400, key if page == hit else (key + j + 1) & 0xffff)
            if trial % 11 == 0 or rng.randrange(3) == 0:
                C.memset(root + offset, 0, 0x400)
        value = rng.choice((0, 1, 2, 255))
        check("sparse_bits_detach", root)
        check("sparse_bits_create", root)
        check("sparse_bits_trim", root, sid)
        check("sparse_bits_clear", root, root + 0x20)
        check("sparse_bits_destroy", root, root + 0x20)
        check("sparse_bits_write", root, sid, bit, value)
        check("sparse_chain_write", root, root + descriptor, bit, value)
        check("sparse_bits_test", root, sid, bit)
        check("sparse_bits_no_pages", root, sid)
        check("sparse_bits_population", root, sid)
        check("sparse_bits_available", root)
        if live:
            check("sparse_bits_release_page", root, root + descriptor, rng.choice(live))
        check("sparse_bits_attach", root, root + sets, root + pages)
    print(f"sparse bitsets: {calls} matching calls, all state and fill arguments")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("index_list_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/sparse_bits.cpp"])
        compare(mem, lib)


if __name__ == "__main__":
    main(sys.argv[1])
