"""Replay direction selection and the two blend-state consumers."""
import ctypes as C
import struct
import sys
from statistics import median

import replay

CASES = 20000
FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("004b5650", "pick_primary"), ("004b5750", "pick_secondary"), ("004b5850", "pick_range"),
    ("004b4b50", "apply_primary"), ("004b4c40", "apply_secondary"), ("004b5b30", "direction_at"),
    ("004b5b50", "nearest_direction"))]


def benchmark(lib):
    lib.time_selection.restype = C.c_double
    lib.time_selection.argtypes = [C.c_int] * 4 + [C.POINTER(C.c_uint)]
    for kind, name in enumerate(("angle", "apply", "range")):
        for size in (2, 4, 8, 16, 32, 64, 128):
            times = [[], []]
            for i in range(31):
                checks = []
                for side in (i % 2, 1 - i % 2):
                    total = C.c_uint()
                    times[side].append(lib.time_selection(size, kind, side * 2, 64, C.byref(total)))
                    checks.append(total.value)
                if checks[0] != checks[1]:
                    raise AssertionError(f"timed checksum {name=} {size=}")
            ratio = median(a/b for a, b in zip(*times))
            print(f"{name} {size} {median(times[0]):.2f} -> {median(times[1]):.2f} ns {ratio:.3f}x", flush=True)


def main(eboot, bench=False):
    source = "evil/shared/engine/source/omaha/animation/blend_selection.cpp"
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("blend_selection_probe.cpp", tmp, [source, "../enhanced/" + source])
        guard = C.c_uint64(188)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        if bad := lib.verify_selection(CASES):
            raise AssertionError(f"blend selection mismatch {bad}")
        va = 0x004b5850
        old = bytes(image.view[va:va+12])
        lib.range_override.restype = C.c_void_p
        lib.run_range_caller.argtypes = [C.c_void_p]
        lib.run_range_caller.restype = None
        a, b = C.create_string_buffer(512 * 48), C.create_string_buffer(512 * 48)
        lib.run_range_caller(a)
        try:
            image.view[va:va+12] = b"\x48\xb8" + struct.pack("<Q", lib.range_override()) + b"\xff\xe0"
            lib.run_range_caller(b)
        finally:
            image.view[va:va+12] = old
        if a.raw != b.raw or not any(a.raw):
            raise AssertionError("blend slot caller mismatch")
        print(f"blend selection matched {CASES:,} cases and 93 guard layouts", flush=True)
        if bench:
            benchmark(lib)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
