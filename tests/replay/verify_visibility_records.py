"""Walk 64-byte visibility records, including the actual insertion and both lists."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0083d2c0", "visibility_filter_records"), ("ps4-0133", "0083ceb0", "visibility_walk")]
CASES = 10000
BASE = "evil/shared/engine/source/engine/gfx/"


def check_jobs(lib, image, install, bench):
    lib.prepare_job.argtypes = [C.c_uint, C.c_int]
    lib.prepare_job.restype = C.c_uint
    lib.active_query.restype = C.c_void_p
    lib.measure_job.argtypes = [C.c_bool, C.c_uint]
    lib.measure_job.restype = C.c_double
    va = 0x0083d2c0
    original = bytes(image.view[va:va+12])
    query = 0x00f52740
    old = bytes(image.view[query:query+12])
    for layout in range(8):
        times = [[], []]
        for seed in range(41):
            passed = lib.prepare_job(seed, layout)
            if (layout == 5 and passed != 512) or (layout == 6 and passed) or (layout == 7 and not 0 < passed < 512):
                raise AssertionError(f"unexpected occlusion {layout=} {passed=}")
            for side in (seed % 2, 1 - seed % 2):
                # For live depth, isolate the effect of the new query. Both
                # timed paths use the existing enhanced record filter and walk.
                if side or layout >= 5:
                    install(va)
                    if side and layout >= 5:
                        image.view[query:query+12] = b"\x48\xb8" + struct.pack("<Q", lib.active_query()) + b"\xff\xe0"
                try:
                    t = lib.measure_job(side or layout >= 5, 80 if bench else 0)
                    if t < 0:
                        raise AssertionError(f"job {seed=} {layout=} {side=} differs")
                    times[side].append(t)
                finally:
                    image.view[va:va+12] = original
                    image.view[query:query+12] = old
        if bench:
            ratio = median(a / b for a, b in zip(*times))
            print(f"job {layout=} {median(times[0]):.3f} -> {median(times[1]):.3f} us {ratio:.3f}x", flush=True)


def benchmark(lib):
    samples = 41
    ns = (C.c_double * (2 * samples))()
    lib.time_filters.argtypes = [C.c_uint, C.c_int, C.c_uint, C.c_uint, C.POINTER(C.c_double)]
    for mode in (0, 8, 12):
        for layout in ((2, 3, 4) if not mode else range(4)):
            hits = lib.time_filters(mode, layout, samples, 32, ns)
            old, new = ns[:samples], ns[samples:]
            ratio = median(a / b for a, b in zip(old, new))
            print(f"{mode=} {layout=} {hits=} {median(old):.2f} -> {median(new):.2f} ns {ratio:.3f}x", flush=True)


def main(eboot, bench=False):
    files = [prefix + BASE + name + ".cpp" for name in ("visibility_records", "packed_bounds", "visibility_append")
             for prefix in ("", "../enhanced/")]
    files.append("../enhanced/external_libraries/umbra/occlusion.cpp")
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("visibility_records_probe.cpp", tmp, files)
        guard = C.c_uint64(188)
        limits = (C.c_float * 20)()
        limits[8] = 2**-23
        struct.pack_into("<Q", image.view, 0x1a1ffa8, C.addressof(limits))
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        lib.filter_target.argtypes = [C.c_uint]
        lib.filter_target.restype = C.c_void_p
        lib.verify_filters.argtypes = [C.c_uint, C.c_uint]
        lib.verify_filters.restype = C.c_int
        lib.verify_walks.argtypes = [C.c_uint, C.c_uint]
        lib.verify_walks.restype = C.c_int

        def install(va):
            fn = lib.filter_target(va)
            if not fn:
                raise AssertionError(f"missing target {va:x}")
            image.view[va:va+12] = b"\x48\xb8" + struct.pack("<Q", fn) + b"\xff\xe0"

        # First run with the untouched executable, including an empty occlusion query.
        # Then compare both callers with identical enhanced children. Finally
        # record every occlusion box and channel notification, with both outcomes.
        for phase, bindings in enumerate(((), (0x00832ab0, 0x00837380), (0x00f52740, 0x007c9830, 0x008387f0, 0x0083be90))):
            for va in bindings:
                install(va)
            if bad := lib.verify_filters(CASES, phase):
                raise AssertionError(f"visibility records {phase=} failure {bad}")
            if bad := lib.verify_walks(CASES, phase):
                raise AssertionError(f"visibility job {phase=} failure {bad}")
            print(f"visibility records and jobs {phase=}: {CASES:,} spans matched", flush=True)
            if phase == 1:
                check_jobs(lib, image, install, bench)
                if bench:
                    benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
