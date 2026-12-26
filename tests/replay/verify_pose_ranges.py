"""Replay complete local and world pose mapping. Add --bench to time three-range callbacks."""
import ctypes as C
from statistics import median
import struct
import sys

import replay
from verify_bone_chain import setup

CASES = 20_000
FUNCTIONS = [("ps4-0133", "0031a410", "map_world_pose"), ("ps4-0133", "0031aca0", "map_local_pose")]
FILES = [prefix + "evil/shared/engine/source/omaha/animation/" + name + ".cpp"
         for prefix in ("", "../enhanced/") for name in ("world_bones", "bone_remap", "pose_ranges")]


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("pose_ranges_probe.cpp", tmp, FILES)
        check = lib.check_pose_ranges
        check.argtypes = [C.c_bool, C.c_uint, C.c_uint, C.c_int, C.c_uint, C.POINTER(C.c_uint64)]
        check.restype = C.c_char_p
        for world, name in ((False, "local"), (True, "world")):
            struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0)
            if error := check(world, 500, 0, 0, 0, None):
                raise AssertionError("zero mask: " + error.decode())
            setup(image)
            if error := check(world, CASES, 0, 0, 0, None):
                raise AssertionError(error.decode())
            print(f"{name}: {CASES:,} full poses and 500 zero-mask cases matched both implementations")
            if bench:
                samples, repeats = 51, 200
                times = (C.c_uint64 * (2 * samples))()
                for count in (8, 40, 108):
                    for mode, label in ((1, "direct"), (2, "sparse"), (3, "adjusted"), (5, "mixed")):
                        if error := check(world, samples, repeats, count, mode, times):
                            raise AssertionError(error.decode())
                        old, new = times[samples:], times[:samples]
                        ratio = median(a / b for a, b in zip(old, new))
                        print(f"{name} {count} {label}: {median(old)/repeats:.1f} / "
                              f"{median(new)/repeats:.1f} ns {ratio:.3f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
