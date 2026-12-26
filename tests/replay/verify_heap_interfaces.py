"""Replay the heap front ends with the same allocation outcomes and call traces on both sides."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U8, U32, U64, run

SPECS = [
    ("000b0a30", "pool_heap_reset", None, P),
    ("000b0aa0", "pool_heap_alloc", P, P, U64),
    ("000b0af0", "pool_heap_alloc_aligned", P, P, U64, U64),
    ("000b0b50", "pool_heap_resize", P, P, P, U64),
    ("000b0bd0", "pool_heap_free", None, P, P),
    ("000b0c60", "pool_heap_usable_size", U64, P, P),
    ("000b4f20", "heap_handle_clear", None, P),
    ("000b4f30", "heap_handle_init", None, P, U64, P),
    ("000b4f80", "heap_handle_ready", U8, P),
    ("000b4f90", "heap_handle_used", U64, P),
    ("000b4fc0", "heap_handle_alloc", P, P, U64),
    ("000b4fd0", "heap_handle_alloc_aligned", P, P, U64, U64),
    ("000b4ff0", "heap_handle_resize", P, P, P, U64),
    ("000b5000", "heap_handle_free", None, P, P),
    ("000b4bd0", "main_heap_alloc", P, U64, U32),
    ("000b4c00", "main_heap_free", None, P),
    ("000b4d00", "scratch_heap_alloc", P, U64, U32),
    ("000b4d20", "scratch_heap_resize", P, P, U64),
    ("000b4d40", "scratch_heap_free", None, P),
    ("000b4d60", "scratch_heap_alloc_aligned", P, U64, U32, U32),
    ("000b54b0", "scratch_buffer_init", None, P, U64, U32),
    ("000b54e0", "scratch_buffer_release", None, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0xb0a30)
    buf = C.create_string_buffer(0x400)
    base = C.addressof(buf)
    pool, handle, scratch = base, base + 0x100, base + 0x140
    t.watch(base, len(buf))
    t.globals(0x1afa180, 2 * 0x1d0)

    def account(block, value):
        struct.pack_into("<Q", buf, 0x58, value)
        t.log.append(("account", bytes(buf[:0x88])))

    def usable(p):
        if not p:
            return 0
        return old_size if p == old else new_size

    def allocated(*args):
        return result

    t.stub(0xb6f40, U64, [P], lambda _: footprint)
    t.stub(0xb5b40, U64, [P], lambda _: 0)
    t.stub(0xb5940, P, [P, U64, U32], lambda *_: new_heap)
    t.stub(0xb0020, U64, [P], lambda _: measured)
    t.stub(0xaf4b0, None, [P, U64], account)
    t.stub(0xb5b60, P, [P, U64], allocated)
    t.stub(0xb6b70, P, [P, U64, U64], allocated)
    t.stub(0xb69e0, P, [P, P, U64], allocated)
    t.stub(0xb6410, None, [P, P])
    t.stub(0xb6f60, U64, [P], usable)
    t.stub(0xb48f0, P, [U64, U32], lambda *_: base + 0x200)
    t.stub(0xb6fa0, U64, [P], lambda _: measured)
    t.stub(0x1009cb0, P, [P, U64, U32, U8], allocated)
    t.stub(0x1009e00, P, [P, P, U64], allocated)
    t.stub(0x1009f70, None, [P, P])
    t.stub(0x100a040, P, [P, U64, U32, U32, U8], allocated)

    for i in range(512):
        buf.raw = rng.randbytes(len(buf))
        measured, footprint = rng.getrandbits(64), rng.getrandbits(64)
        old_size, new_size = rng.getrandbits(64), rng.getrandbits(64)
        old = None if i % 5 == 0 else base + 0x220
        result = rng.choice((None, old, base + 0x300))
        new_heap = base + 0x1c0 if i % 7 else None
        n = rng.choice((0, 1, 0x420, 0xff00, rng.getrandbits(64)))
        align, category = 1 << rng.randrange(32), rng.getrandbits(32)
        t.check("pool_heap_reset", pool)
        t.check("pool_heap_alloc", pool, n)
        t.check("pool_heap_alloc_aligned", pool, n, align)
        t.check("pool_heap_resize", pool, old, n)
        t.check("pool_heap_free", pool, old)
        t.check("pool_heap_usable_size", pool, old)
        if i % 2:
            t.check("heap_handle_clear", handle)
        t.check("heap_handle_init", handle, n, base + 0x180)
        t.check("heap_handle_ready", handle)
        t.check("heap_handle_used", handle)
        t.check("heap_handle_alloc", handle, n)
        t.check("heap_handle_alloc_aligned", handle, n, align)
        t.check("heap_handle_resize", handle, old, n)
        t.check("heap_handle_free", handle, old)
        t.check("main_heap_alloc", n, category)
        t.check("main_heap_free", old)
        t.check("scratch_heap_alloc", n, category)
        t.check("scratch_heap_resize", old, n)
        t.check("scratch_heap_free", old)
        t.check("scratch_heap_alloc_aligned", n, rng.getrandbits(32), category)
        t.check("scratch_buffer_init", scratch, n, category)
        t.check("scratch_buffer_release", scratch)


def main(eboot):
    run(eboot, "heap_interfaces.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
