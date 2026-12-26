"""Extruded world volumes, point masks and nearest-surface updates."""
import ctypes as C
import struct
import sys
from statistics import median

import replay

CASES = 10000
FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("00235bc0", "volume_contains"), ("00236120", "volume_box"), ("00090b20", "triangle_distance"),
    ("002361f0", "volume_nearest"), ("00236770", "volume_distance"))]


def check_caller(lib, image, bench):
    lib.prism_target.argtypes = [C.c_uint]
    lib.prism_target.restype = C.c_void_p
    lib.prism_caller.argtypes = [C.c_int, C.c_int, C.c_int, C.c_uint, C.POINTER(C.c_double), C.c_void_p]

    def redirect(va):
        image.view[va:va+12] = b"\x48\xb8" + struct.pack("<Q", lib.prism_target(va)) + b"\xff\xe0"

    # Hold the existing enhanced winding helper constant. Switch only the two
    # new entry points. The distance wrapper remains the executable's code.
    redirect(0x000a3e40)
    addresses = (0x00235bc0, 0x002361f0)
    saved = {va: bytes(image.view[va:va+12]) for va in addresses}
    for n in (1, 2, 7, 16, 40):
        for kind, name in enumerate(("first", "last", "miss", "side", "outside", "inside")):
            times = [[], []]
            for seed in range(31 if bench else 5):
                outputs = []
                for mode in (seed % 2, 1 - seed % 2):
                    if mode:
                        for va in addresses:
                            redirect(va)
                    ns = C.c_double()
                    data = C.create_string_buffer(128 * 16 + 15)
                    output = (C.addressof(data) + 15) & ~15
                    try:
                        if lib.prism_caller(n, kind, 4 if bench else 0, seed, C.byref(ns), output):
                            raise AssertionError(f"unexpected mask {n=} {name=}")
                        outputs.append(C.string_at(output, 128 * 16))
                        times[mode].append(ns.value)
                    finally:
                        for va in addresses:
                            image.view[va:va+12] = saved[va]
                if outputs[0] != outputs[1]:
                    raise AssertionError(f"volume caller {n=} {name=} {seed=}")
            if bench:
                speedup = median(a/b for a, b in zip(*times))
                print(f"{n:2d} {name} {median(times[0]):.1f} -> {median(times[1]):.1f} ns {speedup:.3f}x", flush=True)


def main(eboot, bench=False):
    path = "evil/shared/engine/source/omaha/objects/prism_volume.cpp"
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        files = [path, "../enhanced/" + path, "../enhanced/evil/shared/engine/source/engine/math/polygon_winding.cpp"]
        lib = replay.build("prism_volume_probe.cpp", tmp, files)
        guard = C.c_uint64(188)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        struct.pack_into("<4I", image.view, 0x1ac62b0, 0, 0, 0, 0xffffffff)
        for va, v in ((0x1ac6300, .01), (0x1ac6320, 1e-5), (0x1ac6330, 1e-10),
                      (0x1ac6340, 3.4028234663852886e38), (0x1ac6350, -3.4028234663852886e38),
                      (0x1ac6380, -1.), (0x1ac63c0, .5)):
            struct.pack_into("<4f", image.view, va, *([v] * 4))
        if bad := lib.verify_prism(CASES):
            raise AssertionError(f"prism failure {bad}")
        print(f"world volume matched {CASES:,} cases", flush=True)
        check_caller(lib, image, bench)
        # The tolerance table uses a vector comparison, even for one edge.
        struct.pack_into("<4f", image.view, 0x1ac6330, .25, .125, .375, .5)
        struct.pack_into("<4f", image.view, 0x1ac6320, .5, .5, .5, .5)
        if bad := lib.verify_prism(1000):
            raise AssertionError(f"prism threshold failure {bad}")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
