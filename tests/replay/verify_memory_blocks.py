"""Replay the fixed pool's two interfaces and the index heap's sizes and links."""
import ctypes as C
import random
import struct
import sys

import replay

P, U16, U32, U64 = C.c_void_p, C.c_uint16, C.c_uint32, C.c_uint64
SPECS = [
    ("000b0550", "fixed_pool_alloc", P),
    ("000b0620", "fixed_pool_free", None, P),
    ("000b25e0", "fixed_pool_alloc_index", U16),
    ("000b2700", "fixed_pool_free_index", None, U16),
    ("000b27a0", "fixed_pool_address", P, U32),
    ("000b0f40", "index_heap_header_bytes", U64),
    ("000b12e0", "index_heap_capacity", U64),
    ("000b1b00", "index_heap_payload_bytes", U64, U64),
    ("000b1b30", "index_heap_block_bytes", U32, U64),
    ("000b1fd0", "index_heap_offset", U64, P),
    ("000b1fe0", "index_heap_payload_offset", U64, U64),
    ("000b2000", "index_heap_block_offset", U64, U64),
    ("000b2020", "index_heap_head", U64),
    ("000b2030", "index_heap_tail", U64),
    ("000b2040", "index_heap_cursor", U64),
    ("000b2060", "index_heap_previous", U64, U64),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(mem, lib):
    lib.memory_block_function.argtypes = [U64]
    lib.memory_block_function.restype = P
    pairs = {}
    for va, name, result, *args in SPECS:
        fn = lib.memory_block_function(int(va, 16))
        if not fn:
            raise AssertionError(f"missing or duplicate {name}")
        pairs[name] = (mem.function(int(va, 16), result, P, *args), C.CFUNCTYPE(result, P, *args)(fn))

    calls = 0

    def check(buf, name, *args):
        nonlocal calls
        calls += 1
        original, faithful = pairs[name]
        before = bytes(buf)
        expected = original(buf, *args)
        after = bytes(buf)
        C.memmove(buf, before, len(before))
        got = faithful(buf, *args)
        if expected != got or after != bytes(buf):
            raise AssertionError(f"call {calls} {name}{args}: expected {expected}, got {got}, "
                                 f"state changed differently: {after != bytes(buf)}")

    rng = random.Random(0xB0550)
    for i in range(1024):
        # All touched data, including the optional bitmap, lives in this one snapshot.
        large = i in (0, 1, 2, 3)
        count = 65536 if large else 96
        stride = 4 if large else rng.choice((4, 8, 13, 16, 32, 48))
        offset = rng.randrange(stride - 3)
        buf = C.create_string_buffer(rng.randbytes(0x100 + count // 8 + count * stride))
        base = C.addressof(buf)
        words = base + 0x100
        slots = words + count // 8
        struct.pack_into("<Q", buf, 0xd0, words)
        used = rng.choice((0, 1 << 63, (1 << 63) - 1, rng.getrandbits(64)))
        struct.pack_into("<QQ", buf, 0x58, used, rng.getrandbits(64))
        index = 0xffff if large else rng.choice((0, 31, 32, 63, 64, 95, rng.randrange(count)))
        bitmap = base + 0xc0 if i % 2 else 0
        available = 0 if i % 5 == 4 else 1
        struct.pack_into("<QQIIH4xH", buf, 0x80, slots, bitmap, stride, offset, available, index)
        next_index = 0xffff if i % 3 != 2 else (index + 1) % count
        struct.pack_into("<HH", buf, slots - base + stride * index + offset, next_index, 0xfefe)
        initial = bytes(buf)
        check(buf, "fixed_pool_address", rng.getrandbits(32))
        check(buf, "fixed_pool_alloc")
        check(buf, "fixed_pool_free", slots + index * stride)
        # Also exercise the index form on the original exhausted and sentinel states.
        if i % 2 or not available:
            C.memmove(buf, initial, len(initial))
        check(buf, "fixed_pool_alloc_index")
        if i % 3 == 0:
            struct.pack_into("<H", buf, 0x9e, 0xfffe)
        check(buf, "fixed_pool_free_index", index)

        arena = C.create_string_buffer(rng.randbytes(0x400))
        block = rng.randrange(0x2c0)
        wide = rng.choice((0, 1, 2, 255))
        payload = block + (64 if wide else 32)
        address = C.addressof(arena) + 0x100
        struct.pack_into("<Q", arena, 0x30, address)
        struct.pack_into("<B", arena, 0xc4, wide)
        struct.pack_into("<I", arena, 0x100 + block, rng.choice((0, 0xffffffff, rng.getrandbits(32))))
        for name in ("header_bytes", "capacity", "head", "tail", "cursor"):
            check(arena, "index_heap_" + name)
        for name in ("payload_bytes", "block_bytes"):
            check(arena, "index_heap_" + name, payload)
        check(arena, "index_heap_offset", address + payload)
        check(arena, "index_heap_payload_offset", rng.getrandbits(64))
        check(arena, "index_heap_block_offset", rng.getrandbits(64))
        check(arena, "index_heap_previous", block)
    print(f"memory_blocks: {calls} calls matched, including all bytes of each arena")


def main(eboot):
    with replay.tempdir() as tmp:
        sources = ["evil/shared/engine/source/engine/memory/" + f for f in ("fixed_pool.cpp", "index_heap.cpp")]
        lib = replay.build("memory_blocks_probe.cpp", tmp, sources)
        with replay.map_image(eboot) as mem:
            compare(mem, lib)


if __name__ == "__main__":
    main(sys.argv[1])
