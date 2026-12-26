"""Exercise relocatable node pools, including list-to-list moves and cursor advancement."""
import ctypes as C
import random
import struct
import sys

import replay

P, B, U16, U32, U64 = C.c_void_p, C.c_bool, C.c_uint16, C.c_uint32, C.c_uint64
SPECS = [
    ("00076d30", "index_list_init", None, U64, U16, U16, P, P),
    ("00076e10", "index_list_prepend", U32, U16),
    ("00076e90", "index_list_remove", U32, U16, U64),
    ("00076f10", "index_list_take_unlinked", U16),
    ("00076f80", "index_list_unlinked", B, U64),
    ("00076fa0", "index_list_take_reserved", U16, B, P),
    ("00077010", "index_list_push_front", U32, B, P),
    ("00077100", "index_list_push_back", U32, B, P),
    ("000771f0", "index_list_insert_before", U32, P, U16),
    ("00077290", "index_list_release_front", U32, P, U64),
    ("00077310", "index_list_release_back", U32, P, U64),
    ("00077390", "index_list_move_front", None, P, P, U16),
    ("00077410", "index_list_move_back", None, P, P, U16),
    ("00077490", "index_list_move_before", None, P, P, U16, U16),
    ("00077520", "index_cursor_move_before", None, P, P, U16),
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

    rng = random.Random(0x76d30)
    calls = 0
    for trial in range(1024):
        # Give the unchecked sentinel stores real space (B0291). Exercise displacement
        # fields pointing behind the header as well as in front of it.
        exhausted = trial < 4
        slots = 65536 if exhausted else 64
        buf = C.create_string_buffer(rng.randbytes(0x180 + slots * 4))
        root = C.addressof(buf)
        pool, links = (0x80 + slots * 4, 0x60) if trial & 1 else (0x60, 0x100)
        a, b, cursor = root, root + 8, root + 16
        cap = 16 if exhausted else rng.randint(4, slots)
        reserved = rng.randrange(1, min(5, cap - 1))
        ids = list(range(cap - reserved))
        rng.shuffle(ids)
        start = len(ids) if exhausted else rng.randrange(1, len(ids))
        # Only the large arenas can safely exercise the 0xffff stores. A random
        # split at len(ids) would also exhaust a 64-slot pool.
        split = len(ids) if exhausted else rng.randrange(start, len(ids))
        src, dst, free = ids[:start], ids[start:split], ids[split:]

        if not free and slots <= END:
            raise AssertionError("exhausted trial needs storage for the sentinel")

        def chain(offset, items):
            struct.pack_into("<HHI", buf, offset, items[0] if items else END, items[-1] if items else END, len(items))
            for j, node in enumerate(items):
                struct.pack_into("<HH", buf, links + 4 * node, items[j + 1] if j + 1 < len(items) else END,
                                 items[j - 1] if j else END)

        chain(0, src)
        chain(8, dst)
        chain(pool + 0x24, free)
        struct.pack_into("<QQQHHHHH", buf, pool, (0x30 - pool) % (1 << 64),
                         (links - pool - 8) % (1 << 64), 12, cap, reserved, cap, cap - reserved,
                         rng.randrange(cap + 1))
        for i in range(cap - reserved, cap):
            struct.pack_into("<HH", buf, links + 4 * i, END, END)
        node = rng.choice(src)
        move = END if trial % 11 == 0 else node
        same = trial % 3 == 0
        target = a if same else b
        dest = src if same else dst
        before = rng.choice(dest) if dest else END
        struct.pack_into("<QHH", buf, 16, root + pool, src[0], move)
        initial = bytes(buf)

        def check(name, *args):
            nonlocal calls
            calls += 1
            original, faithful = pairs[name]
            obj = cursor if name == "index_cursor_move_before" else root + pool
            C.memmove(buf, initial, len(initial))
            result = original(obj, *args)
            after = bytes(buf)
            C.memmove(buf, initial, len(initial))
            got = faithful(obj, *args)
            if got != result or bytes(buf) != after:
                raise AssertionError((trial, name, result, got, src, dst, free, args))

        n = 0 if trial % 16 == 0 else cap
        check("index_list_init", rng.getrandbits(32), n, (trial % (n + 1)), root + 0x30, root + links)
        check("index_list_prepend", END if trial & 2 else src[0])
        check("index_list_remove", src[0], node)
        check("index_list_take_unlinked")
        check("index_list_unlinked", rng.randrange(cap))
        check("index_list_take_reserved", trial & 2, b)
        check("index_list_push_front", trial & 1, b)
        check("index_list_push_back", trial & 1, b)
        check("index_list_insert_before", a, node)
        check("index_list_release_front", a, node)
        check("index_list_release_back", a, node)
        check("index_list_move_front", a, target, move)
        check("index_list_move_back", a, target, move)
        check("index_list_move_before", a, target, move, before)
        check("index_cursor_move_before", a, target, before)
    print(f"index lists: {calls} matching calls and complete arenas")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("index_list_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/index_list.cpp"])
        compare(mem, lib)


if __name__ == "__main__":
    main(sys.argv[1])
