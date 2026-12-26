"""Run the portal rasterizer from the original image, faithful source and enhanced override."""
import ctypes as C
from statistics import median
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f615f0", "raster_portal"), ("ps4-0133", "00f626a0", "init_raster_constants")]
FILE = "external_libraries/umbra/portal_raster.cpp"
CASES = 30000


def benchmark(lib):
    rounds, repeats = 41, 12
    samples = (C.c_uint64 * (3 * rounds))()
    lib.time_raster.argtypes = [C.c_int, C.c_int, C.c_int, C.POINTER(C.c_uint64)]
    lib.time_raster.restype = C.c_int
    labels = ("1x1", "16x1", "5x2", "4x5", "4x5 sparse", "7x6", "16x16 full", "16x16 reject",
              "16x16 partial", "mixed")
    for mode, name in enumerate(labels):
        hits = lib.time_raster(mode, rounds, repeats, samples)
        if hits < 0:
            raise AssertionError(f"{name} benchmark hit counts disagree")
        orig, faithful, wide = [samples[i*rounds:(i+1)*rounds] for i in range(3)]
        ns = [round(median(t) / (128 * repeats), 2) for t in (orig, faithful, wide)]
        ratio = median(a / b for a, b in zip(orig, wide))
        print(f"{name:15} {hits:3}/128 original, faithful, enhanced {ns} ns, {ratio:.2f}x", flush=True)


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot):
        files = [FILE, "../enhanced/" + FILE, "external_libraries/umbra/portal_coverage.cpp",
                 "../enhanced/external_libraries/umbra/portal_coverage.cpp",
                 "../enhanced/external_libraries/umbra/occlusion.cpp"]
        lib = replay.build("portal_raster_probe.cpp", tmp, files)
        lib.init_portal_raster.argtypes = []
        lib.init_portal_raster.restype = C.c_uint
        if bad := lib.init_portal_raster():
            raise AssertionError(f"raster constant initialization case {bad-1} differs")
        lib.verify_guarded_raster.argtypes = []
        lib.verify_guarded_raster.restype = C.c_uint
        if bad := lib.verify_guarded_raster():
            raise AssertionError(f"guarded raster case {bad-1} differs")
        lib.verify_pixels.argtypes = []
        lib.verify_pixels.restype = C.c_uint
        if bad := lib.verify_pixels():
            raise AssertionError(f"one-pixel portal {bad-1} differs")
        lib.verify_raster.argtypes = [C.c_uint, C.POINTER(C.c_uint)]
        lib.verify_raster.restype = C.c_uint
        hits = C.c_uint()
        if bad := lib.verify_raster(CASES, C.byref(hits)):
            raise AssertionError(f"portal raster case {bad-1} differs")
        print(f"portal raster identical for 256 initializations, 512 guarded layouts, 4096 pixels "
              f"and {CASES} cases ({hits.value} changed)", flush=True)
        rounds = 41 if bench else 0
        times = (C.c_double * (3 * rounds))()
        lib.portal_pipeline.argtypes = [C.c_int, C.POINTER(C.c_double)]
        visible = lib.portal_pipeline(rounds, times)
        if visible <= 0:
            raise AssertionError(f"portal pipeline {visible=}")
        print(f"64 portal passes matched with {visible}/2048 boxes visible", flush=True)
        if bench:
            old, prior, new = [times[j*rounds:(j+1)*rounds] for j in range(3)]
            print(f"pass ns {median(old):.1f} -> {median(prior):.1f} -> {median(new):.1f} "
                  f"original {median(a/b for a,b in zip(old,new)):.3f}x "
                  f"incremental {median(a/b for a,b in zip(prior,new)):.3f}x", flush=True)
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
