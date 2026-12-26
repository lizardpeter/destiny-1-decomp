"""Compare packed array storage, allocation generations, holes, iteration and rebasing."""
import ctypes as C
import random
import struct

import replay
from memory_calls import Calls, P, U8, U16, U32, U64

I32 = C.c_int32
SPECS = [
    ("00074240", "data_array_create", P, P, I32, U64, U32, P),
    ("000743d0", "data_array_required_bytes", U64, I32, U64, U32),
    ("00074400", "data_array_init", P, P, P, I32, U64, U32),
    ("00074560", "data_array_destroy", None, P),
    ("00074640", "data_array_enable", None, P),
    ("00074650", "data_array_reset", None, P),
    ("00074740", "data_array_disable", None, P),
    ("00074760", "data_array_free", None, P, U32),
    ("00074820", "data_array_alloc", U32, P),
    ("00074930", "data_array_alloc_at", U32, P, I32),
    ("00074a00", "data_array_lookup", P, P, U32),
    ("00074a30", "data_array_at", P, P, I32),
    ("00074a60", "data_array_handle", U32, P, I32),
    ("00074a80", "data_array_iter_begin", None, P, P),
    ("00074a90", "data_array_iter_next", P, P),
    ("00074b50", "data_array_count", I32, P),
    ("00074b60", "data_array_extent", I32, P),
    ("00074b70", "data_array_rebase", P, P),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x74240)
    buf = C.create_string_buffer(0x1800)
    base = C.addressof(buf)
    alloc, name, it = base + 16, base + 64, base + 112
    t.watch(base, len(buf))

    def allocate(a, size):
        t.log.append(("allocate", a, size))
        return None if fail else array

    def release(a, ptr):
        t.log.append(("release", a, ptr, C.string_at(ptr, 0x78)))

    def fill(p, byte, size):
        if not base <= p <= base + len(buf) - size:
            raise AssertionError(("fill", p, size))
        return C.memset(p, byte, size)

    get = C.CFUNCTYPE(P, P, U64)(allocate)
    put = C.CFUNCTYPE(None, P, P)(release)
    t.stub(0x65030, P, [P, P, U64], C.memmove)
    t.stub(0x12aa980, P, [P, U32, U64], fill)
    t.check("data_array_rebase", None)
    for i in range(512):
        C.memmove(base, rng.randbytes(len(buf)), len(buf))
        struct.pack_into("<QQQ", buf, 16, alloc + 8, C.cast(get, P).value, C.cast(put, P).value)
        array = base + 0x100 + 8 * (i & 7)
        count = rng.choice([0, 1, 2, 3, 4, 7, 31, 32, 33, 64, 65, 96])
        stride = rng.choice([2, 3, 4, 8, 12, 16, 32, 48])
        bits = rng.randrange(9)
        fail = i % 5 == 0
        t.check("data_array_required_bytes", rng.getrandbits(32), rng.getrandbits(64), rng.getrandbits(32))
        t.check("data_array_required_bytes", count, stride, bits)
        ptr = t.check("data_array_create", name, count, stride, bits, alloc)
        if ptr:
            t.check("data_array_destroy", ptr)
        t.check("data_array_init", array, name, count, stride, bits)
        if i & 1:
            U16.from_address(array + 0x4a).value |= 8
        t.check("data_array_enable", array)
        if i % 3 == 0:
            U16.from_address(array + 0x64).value = 0xfffe
        t.check("data_array_alloc_at", array, -1)
        t.check("data_array_alloc_at", array, count)
        if count:
            last = t.check("data_array_alloc_at", array, count - 1)
            t.check("data_array_alloc_at", array, count - 1)
            t.check("data_array_lookup", array, last)
            t.check("data_array_lookup", array, last ^ 0x10000)
            t.check("data_array_at", array, count - 1)
            t.check("data_array_handle", array, count - 1)
        first = t.check("data_array_alloc", array)
        t.check("data_array_alloc", array)
        t.check("data_array_alloc", array)
        t.check("data_array_at", array, -1)
        t.check("data_array_handle", array, -1)
        t.check("data_array_at", array, count)
        t.check("data_array_lookup", array, 0xffffffff)
        if first != 0xffffffff:
            t.check("data_array_free", array, first)
            newer = t.check("data_array_alloc", array)
            assert not t.check("data_array_lookup", array, first)
            assert t.check("data_array_lookup", array, newer)
            # B0352: the old handle still releases the new generation at this index.
            t.check("data_array_free", array, first)
            assert not t.check("data_array_lookup", array, newer)
        if count > 32:
            t.check("data_array_alloc_at", array, 31)
            t.check("data_array_alloc_at", array, 32)
        t.check("data_array_iter_begin", it, array)
        for _ in range(10):
            if not t.check("data_array_iter_next", it):
                break
        t.check("data_array_iter_next", it)
        if count:
            t.check("data_array_free", array, last)
        t.check("data_array_count", array)
        t.check("data_array_extent", array)
        t.check("data_array_disable", array)
        t.check("data_array_reset", array)
        C.memset(array, 0, 16)
        if i % 3 == 0:
            U64.from_address(array + 0x68).value = 0
        if i % 4 == 0:
            U64.from_address(array + 0x70).value = 0
        t.check("data_array_rebase", array)
        t.check("data_array_destroy", array)

    # Exact counts and strides supplied by the caller at 000f3380. The last
    # slot makes iteration cross long runs of unoccupied words.
    t.regions.clear()
    buf = C.create_string_buffer(0xd000)
    base = C.addressof(buf)
    alloc, name, it, array = base + 16, base + 64, base + 112, base + 256
    t.watch(base, len(buf))
    struct.pack_into("<QQQ", buf, 16, alloc + 8, C.cast(get, P).value, C.cast(put, P).value)
    fail = False
    for count, stride in ((256, 184), (1024, 20)):
        t.check("data_array_create", name, count, stride, 0, alloc)
        t.check("data_array_enable", array)
        last = t.check("data_array_alloc_at", array, count - 1)
        assert U32.from_address(array + 0x60).value == 0  # B0353
        t.check("data_array_iter_begin", it, array)
        t.check("data_array_iter_next", it)
        t.check("data_array_iter_next", it)
        t.check("data_array_free", array, last)
        t.check("data_array_destroy", array)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("memory_blocks_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/data_array.cpp"])
        with replay.map_image(eboot) as mem:
            t = Calls(mem, lib, SPECS)
            compare(t)
            print(f"data_array.cpp: {t.calls} comparisons, including all watched bytes and call traces")
