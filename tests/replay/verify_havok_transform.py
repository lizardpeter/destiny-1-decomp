"""Check the Havok transform-chain implementations against the original's outputs and return pointer."""
import ctypes as C
import statistics
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c975c0", "unwrap_transforms")]
FILE = "external_libraries/havok/transform_chain.cpp"
CASES = 100_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("havok_transform_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        lib.compare_chain.argtypes = [C.c_void_p, C.c_uint, C.c_bool]
        original = image.addr + 0x00c975c0
        for wide in (False, True):
            error = lib.compare_chain(original, CASES, wide)
            if error:
                raise AssertionError(f"transform chain case {error}, {wide=}")
        print(f"{CASES} chains identical in both implementations")
        if bench:
            lib.time_chain.argtypes = [C.c_void_p, C.c_uint, C.c_uint]
            lib.time_chain.restype = C.c_double
            for depth in range(5):
                times = {original: [], None: []}
                for i in range(151):
                    for fn in ((original, None) if i % 2 else (None, original)):
                        times[fn].append(lib.time_chain(fn, depth, 25_000))
                before, after = map(statistics.median, times.values())
                ratio = statistics.median(a / b for a, b in zip(times[original], times[None]))
                print(f"{depth} links: {before:.2f} ns original, {after:.2f} ns paired, median speedup {ratio:.2f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
