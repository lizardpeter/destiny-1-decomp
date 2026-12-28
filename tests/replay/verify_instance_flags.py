"""A view's flags for a mesh's instances: frustum, shadow sweep, size and level of detail. Add --bench for timings."""
import ctypes as C
from statistics import median
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00844f90", "instance_flags")]
FOLDER = "evil/shared/engine/source/engine/gfx/"
FILES = [folder + FOLDER + name for name in ("instance_flags.cpp", "mesh_visibility.cpp") for folder in ("", "../enhanced/")]
CASES = 20_000


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("instance_flags_probe.cpp", tmp, FILES)
        guard = C.c_uint64(0x844f90)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        lib.prepare()
        original = C.c_void_p(image.addr + 0x844f90)
        seen = (C.c_uint32 * 8)()
        lib.check_flags.restype = C.c_uint
        if bad := lib.check_flags(original, C.c_uint(CASES), seen):
            raise AssertionError(f"instance flags case {bad - 1} differs")
        # lod, swept past, small and hidden must all have happened (the level is 0 to 3: bits 2 to 4 stay clear)
        if not all(seen[b] for b in (0, 1, 5, 6, 7)):
            raise AssertionError(f"flags not covered: {list(seen)}")
        print(f"instance_flags: {CASES:,} meshes identical in both builds; instances with each bit {list(seen)}", flush=True)
        if bench:
            samples = 51
            times = (C.c_double * (2 * samples))()
            for count in (1, 2, 3, 4, 8, 16, 58, 96):
                if lib.time_flags(original, count, samples, 40_000 // (count + 4), times):
                    raise AssertionError(f"timed flags differ at {count}")
                old, new = times[:samples], times[samples:]
                ratio = median(a / b for a, b in zip(old, new))
                print(f"{count * 4:4} instances {median(old):7.0f} -> {median(new):6.0f} ns {ratio:.2f}x", flush=True)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
