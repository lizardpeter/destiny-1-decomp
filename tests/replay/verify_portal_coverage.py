"""Compare Umbra's portal merge, depth update and both rectangle tests against the pinned PS4 image."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f602c0", "merge_coverage"), ("ps4-0133", "00f60370", "coverage_any"),
             ("ps4-0133", "00f604d0", "coverage_depth"), ("ps4-0133", "00f60740", "update_depth")]
FILE = "external_libraries/umbra/portal_coverage.cpp"
CASES = 30000


def check_walk(lib, image):
    guard = C.c_uint64(0xf60740)
    guard_slot = slice(0x01a1f100, 0x01a1f108)
    saved = bytes(image[guard_slot])
    image[guard_slot] = struct.pack("<Q", C.addressof(guard))
    lib.verify_walk.argtypes = []
    lib.verify_walk.restype = C.c_uint
    lib.update_entry.argtypes = [C.c_int]
    lib.update_entry.restype = C.c_void_p
    entry = slice(0xf60740, 0xf6074c)
    original = bytes(image[entry])
    try:
        for version in range(3):
            if version:
                image[entry] = b"\x48\xb8" + struct.pack("<Q", lib.update_entry(version)) + b"\xff\xe0"
            if bad := lib.verify_walk():
                raise AssertionError(f"portal walk version {version} case {bad-1} differs")
    finally:
        image[entry] = original
        image[guard_slot] = saved


def benchmark(lib):
    rounds, repeats = 51, 16
    samples = (C.c_uint64 * (3 * rounds))()
    lib.time_portal.argtypes = [C.c_int, C.c_int, C.c_int, C.POINTER(C.c_uint64)]
    lib.time_portal.restype = C.c_int
    labels = ("merge full", "merge 4x14", "merge cropped",
              "any miss", "any hit", "any mixed", "depth miss", "depth hit", "depth mixed",
              "write mixed", "write full", "write empty", "write cropped")
    for mode, name in enumerate(labels):
        hits = lib.time_portal(mode, rounds, repeats, samples)
        if hits < 0:
            raise AssertionError(f"{name} benchmark hit counts disagree")
        orig, faithful, wide = [samples[i*rounds:(i+1)*rounds] for i in range(3)]
        ns = [round(median(t) / (256 * repeats), 2) for t in (orig, faithful, wide)]
        ratio = median(a / b for a, b in zip(orig, wide))
        count = f"{hits:3}/256" if mode < 9 else "       "
        print(f"{name:15} {count} original, faithful, enhanced {ns} ns, {ratio:.2f}x", flush=True)


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("portal_coverage_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        lib.verify_merge.argtypes = [C.c_uint]
        lib.verify_update.argtypes = [C.c_uint]
        lib.verify_edges.argtypes = []
        lib.verify_boundaries.argtypes = []
        lib.verify_queries.argtypes = [C.c_uint, C.POINTER(C.c_uint)]
        for test in (lib.verify_merge, lib.verify_edges, lib.verify_queries, lib.verify_update, lib.verify_boundaries):
            test.restype = C.c_uint
        hits = (C.c_uint * 2)()
        if bad := lib.verify_boundaries():
            raise AssertionError(f"portal guarded chain {bad-1} differs")
        if bad := lib.verify_merge(CASES):
            raise AssertionError(f"portal merge case {bad-1} differs")
        if bad := lib.verify_update(CASES):
            raise AssertionError(f"portal depth update case {bad-1} differs")
        if bad := lib.verify_edges():
            raise AssertionError(f"portal single pixel {bad-1} differs")
        if bad := lib.verify_queries(CASES, hits):
            raise AssertionError(f"portal query case {bad-1} differs")
        check_walk(lib, image)
        print(f"portal coverage identical for {CASES} merges, depth updates and rectangle pairs "
              f"({hits[0]} plain and {hits[1]} depth hits), 4096 single pixels, 128 guarded chains "
              "and 512 walk exits", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
