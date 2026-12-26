"""hkpTreeBroadPhase sibling traversal and handle overlap, plus all three mapped callers."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c4b1d0", "query_tree_pairs"), ("ps4-0133", "00c4b9a0", "test_handle_overlap")]
CASES = 12_000


def jump(address):
    return b"\x48\xb8" + struct.pack("<Q", address) + b"\xff\xe0"


def main(eboot, bench=False):
    file = "external_libraries/havok/tree_broadphase.cpp"
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_broadphase_probe.cpp", tmp, [file, "../enhanced/" + file])
        guard = C.c_uint64(0xb1d0)
        struct.pack_into("<Q", image.view, 0x01a1f100, C.addressof(guard))
        image[0xc3a040:0xc3a04c] = jump(C.cast(lib.reserve_pairs, C.c_void_p).value)
        image[0xc3a100:0xc3a10c] = jump(C.cast(lib.grow_pairs, C.c_void_p).value)
        addresses = (0xc4b1d0, 0xc4b9a0, 0xc4b140, 0xc4b920, 0xc4e590, 0xc4b6c0)
        calls = (C.c_void_p * len(addresses))(*(image.addr + va for va in addresses))
        lib.check_broadphase.argtypes = [C.c_void_p, C.c_int]
        if code := lib.check_broadphase(calls, CASES):
            if code == -1:
                raise AssertionError("broadphase registration mismatch")
            raise AssertionError(f"case {code // 10}, check {code % 10} failed")
        lib.query_entry.restype = C.c_void_p
        entry = slice(0xc4b1d0, 0xc4b1dc)
        old = bytes(image[entry])
        for code in (old, jump(lib.query_entry(0)), jump(lib.query_entry(1))):
            image[entry] = code
            if n := lib.check_parent(calls):
                raise AssertionError(f"parent mismatch ({n})")
        image[entry] = old
        print(f"{CASES:,} trees and handle pairs matched both builds, plus 512 queries through +98/+a0/+a8", flush=True)
        if bench:
            benchmark(lib, calls, image, entry, old)


def benchmark(lib, calls, image, entry, old):
    time = lib.time_broadphase
    time.restype = C.c_double
    time.argtypes = [C.c_void_p, C.c_int, C.c_int, C.c_int, C.c_bool, C.POINTER(C.c_uint64)]
    new = jump(lib.query_entry(1))
    for mode, label in enumerate(("pair", "parent narrow", "parent full", "mixed +98")):
        for n in ((128,) if mode in (0, 3) else (1, 4, 16, 64, 128)):
            times = [[], []]
            repeats = (100_000, 6000, 80_000 // n, 4000)[mode]
            for trial in range(31):
                checks = []
                for fast in (trial % 2, 1 - trial % 2):
                    image[entry] = new if fast else old
                    result = C.c_uint64()
                    times[fast].append(time(calls, n, mode, repeats, fast, C.byref(result)))
                    checks.append(result.value)
                if checks[0] != checks[1]:
                    raise AssertionError(f"timed {label} mismatch, {n} leaves")
            a, b = times
            ratio = median(x / y for x, y in zip(a, b))
            print(f"{label:14s} {n:3d} leaves/tree {median(a):.2f} -> {median(b):.2f} ns {ratio:.3f}x", flush=True)
    image[entry] = old


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
