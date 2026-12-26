"""Exercise the engine heap's lock boundaries, accounting and diagnostic paths.

Use a returning diagnostic callback. The deliberate fault for an absent handler is
excluded. A null resize gets a sentinel header to capture the early header lookup.
"""
import ctypes as C
import random
import struct

from memory_calls import P, U8, U16, U32, U64, run

SPECS = [
    ("01009cb0", "engine_heap_alloc", P, P, U64, U32, U8),
    ("01009e00", "engine_heap_resize", P, P, P, U64),
    ("01009f70", "engine_heap_free", None, P, P),
    ("0100a040", "engine_heap_alloc_aligned", P, P, U64, U32, U32, U8),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x1009cb0)
    buf = C.create_string_buffer(0x400)
    base = C.addressof(buf)
    heap, old, new = base + 16, base + 0x280, base + 0x340
    t.watch(base, len(buf))

    def snapshot():
        # Include intermediate state where accounting may still be in flight.
        t.log.append(("state", C.string_at(heap + 0x18, 8), C.string_at(heap + 0x20 + 8 * tag, 8),
                      C.string_at(old - 6, 2), C.string_at(new - 6, 2)))

    def header(p):
        snapshot()
        return (p or old) - 0x20

    def resize(h, p, size):
        snapshot()
        if result:
            U16.from_address(result - 6).value = 0xffff
        return result

    def diagnostic(*args):
        t.log.append(("report", args))
        snapshot()

    bad_heap = C.CFUNCTYPE(None, U32, P)(diagnostic)
    oom = C.CFUNCTYPE(None, U32, P, U64, U32)(diagnostic)
    t.stub(0xb4f80, U8, [P], lambda _: valid)
    t.stub(0x12ab110, U32, [P], lambda _: snapshot() or 0)
    t.stub(0x12ab120, U32, [P], lambda _: snapshot() or 0)
    t.stub(0xb4fc0, P, [P, U64], lambda *_: result)
    t.stub(0xb4fd0, P, [P, U64, U64], lambda *_: result)
    t.stub(0xb4ff0, P, [P, P, U64], resize)
    t.stub(0xb5010, P, [P], header)
    t.stub(0xb4b20, U64, [P], lambda p: sizes[p])
    t.stub(0xb4f90, U64, [P], lambda _: snapshot() or used)
    t.stub(0xb5000, None, [P, P], lambda *_: snapshot())
    t.stub(0xc22b0, None, [U32], lambda _: snapshot())

    for i in range(1024):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        tag = rng.choice([0, 1, 52, rng.randrange(53)])
        U16.from_address(old - 6).value = tag
        valid = i % 7 != 0
        struct.pack_into("<Q", t.mem.view, 0x1a231f0, C.cast(oom if valid else bad_heap, P).value)
        sizes = {old: rng.getrandbits(64), new: rng.getrandbits(64)}
        used = rng.getrandbits(64)
        n = rng.choice([0, 1, 0x100000001, rng.getrandbits(64)])
        result = new if i % 4 else None
        halt = rng.choice([0, 1, 2, 255])
        bits = rng.choice([0, 1, 7, 30, 31, 32, 63, rng.getrandbits(32)])
        t.check("engine_heap_alloc", heap, n, tag, halt)
        t.check("engine_heap_alloc_aligned", heap, n, bits, tag, halt)
        result = [None, old, new][i % 3]
        p = None if i % 11 == 0 else old
        t.check("engine_heap_resize", heap, p, n)
        t.check("engine_heap_free", heap, p)


def main(eboot):
    run(eboot, "engine_heap.cpp", SPECS, compare)
