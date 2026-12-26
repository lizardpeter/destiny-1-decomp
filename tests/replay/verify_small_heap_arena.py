"""Replay arena creation, coalescing, inspection and disposal on the same memory as the original."""
import ctypes as C
import random
import struct
import sys

import replay

P, U64, U32 = C.c_void_p, C.c_uint64, C.c_uint32
SPECS = [
    ("000b5940", "heap_create", P, P, U64, U32),
    ("000b5b40", "heap_destroy", U64, P),
    ("000b6410", "heap_free", None, P, P),
    ("000b6d90", "heap_walk", U64, P, P),
    ("000b6f30", "heap_chunk", P, P),
    ("000b6f40", "heap_footprint", U64, P),
    ("000b6f60", "heap_usable_size", U64, P),
    ("000b6fa0", "heap_used", U64, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]
NUMBERS = slice(0x1afa898, 0x1afa8c8)


def compare(mem, lib):
    rng = random.Random(0xb5940)
    lib.arena_function.restype = P
    lib.arena_function.argtypes = [U64]
    lib.populate.restype = P
    lib.populate.argtypes = [P, U64]
    pairs = {}
    for va, name, ret, *args in SPECS:
        addr = lib.arena_function(int(va, 16))
        if not addr:
            raise AssertionError(name)
        pairs[name] = mem.function(int(va, 16), ret, *args), C.CFUNCTYPE(ret, *args)(addr)

    log = []

    @C.CFUNCTYPE(U64)
    def ticks():
        log.append(("ticks", bytes(mem[NUMBERS])))
        return 0x123456789abcdef

    @C.CFUNCTYPE(P, P, C.c_int, U64)
    def clear(ptr, byte, size):
        log.append(("memset", ptr, byte, size))
        C.memset(ptr, byte, size)
        return ptr

    @C.CFUNCTYPE(None, P)
    def visit(ptr):
        log.append(("visit", ptr))

    @C.CFUNCTYPE(None, P)
    def skip(ptr):
        log.append(("skip", ptr))
        C.c_uint64.from_address(ptr - 0x18).value += 0x20

    for va, stub in ((0x69780, ticks), (0x12aa980, clear)):
        mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(stub, P).value) + b"\xff\xe0"

    calls = 0

    def check(name, *args):
        nonlocal calls
        calls += 1
        original, faithful = pairs[name]
        initial, numbers = bytes(buf), bytes(mem[NUMBERS])
        log.clear()
        expected = original(*args), bytes(buf), bytes(mem[NUMBERS]), list(log)
        C.memmove(buf, initial, len(initial))
        mem[NUMBERS] = numbers
        log.clear()
        actual = faithful(*args), bytes(buf), bytes(mem[NUMBERS]), log
        for label, a, b in zip(("return", "arena", "globals", "calls"), expected, actual):
            if a != b:
                detail = next(i for i in range(len(a)) if a[i] != b[i]) if isinstance(a, bytes) else (a, b)
                raise AssertionError((calls, name, label, detail))
        return actual[0]

    # The setup path includes the two strict size bounds, all alignment residues and
    # already-initialised library parameters. Don't allocate from a tiny misaligned arena.
    for i in range(512):
        buf = C.create_string_buffer(rng.randbytes(0x2300))
        shift = i % 16
        n = rng.choice([0, 0x41f, 0x420, 0x421, 0x424, 0x42f, 0x430, 0x2000,
                        2**64 - 0x10420, 2**64 - 1])
        mem[NUMBERS] = bytes(48) if i % 3 else struct.pack("<6Q", 1, 0x10000, 0, 0, 0x3000, 0x3456)
        if i == 1:
            shift = (1 - C.addressof(buf)) & 15
            n = 0x421
        h = check("heap_create", C.addressof(buf) + shift, n, rng.getrandbits(32))
        if i == 1 and C.c_uint64.from_address(h + 0x10).value != 2**64 - 14:
            raise AssertionError("unaligned top-size wrap")

    # Repeatedly split and rejoin bins and trees. Every free compares all arena bytes,
    # including stale links, the release counter and the header of each neighbour.
    for i in range(96):
        room = rng.choice((0x1000, 0x3000, 0x8000))
        buf = C.create_string_buffer(rng.randbytes(room + 0x100))
        mem[NUMBERS] = bytes(48)
        h = check("heap_create", C.addressof(buf) + (i % 2) * 8, room, 0)
        check("heap_footprint", h)
        check("heap_free", h, None)
        check("heap_usable_size", None)
        check("heap_chunk", None)
        # Shorten the release/trim intervals, including a lazy initialisation during free.
        if i % 3 == 0:
            C.c_uint64.from_address(h + 0x38).value = 1
            C.c_uint64.from_address(h + 0x30).value = 1
            mem[NUMBERS] = bytes(48)
            last = lib.populate(h, 0x200)
            check("heap_free", h, last)
        held = []
        for step in range(240):
            if held and rng.randrange(10) < 4:
                check("heap_free", h, held.pop(rng.randrange(len(held))))
            else:
                n = rng.choice((0, 32, 224, 256, 320, 512, rng.randrange(240), rng.randrange(2048)))
                p = lib.populate(h, n)
                if p:
                    held.append(p)
                    check("heap_chunk", p)
                    check("heap_usable_size", p)
            if step % 31 == 0:
                check("heap_walk", h, visit)
                check("heap_walk", h, None)
                check("heap_used", h)
        rng.shuffle(held)
        for p in held:
            check("heap_free", h, p)
        check("heap_destroy", h)

    # Extra segments and a fencepost, a callback that changes chunk size, and a null top.
    for i in range(128):
        buf = C.create_string_buffer(rng.randbytes(0x1800))
        base = C.addressof(buf)
        h = check("heap_create", base, 0x1000, 0)
        segment = base + 0x1100
        struct.pack_into("<Q", buf, h - base + 0x380, segment)
        struct.pack_into("<3Q", buf, 0x1100, base + 0x1200 - i % 16, 0x180, 0)
        for j in range(12):
            struct.pack_into("<Q", buf, 0x1208 + j * 32, 0x20 | rng.randrange(8))
        if i % 3:
            struct.pack_into("<Q", buf, 0x1328, 0xb)
        if i % 7 == 0:
            struct.pack_into("<Q", buf, h - base + 0x28, 0)
        if i % 2:
            mem[NUMBERS] = bytes(48)
        check("heap_walk", h, visit)
        check("heap_walk", h, None)
        check("heap_used", h)
        check("heap_walk", h, skip)
        check("heap_destroy", h)
        for flags in range(8):
            struct.pack_into("<Q", buf, 0x1208, 0x100 | flags)
            check("heap_usable_size", base + 0x1220)
            if flags in (0, 4):
                check("heap_free", h, base + 0x1220)
    print(f"small_heap_arena: {calls} comparisons, complete arena, globals and callback trace")


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("small_heap_arena_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/memory/small_heap_arena.cpp"])
        with replay.map_image(eboot) as mem:
            compare(mem, lib)


if __name__ == "__main__":
    main(sys.argv[1])
