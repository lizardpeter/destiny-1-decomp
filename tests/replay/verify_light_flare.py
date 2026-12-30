"""engine/gfx/light_flare.cpp (flare_depth_scale, 007faf90) against the original (native replay, replay.py). Where the
flares go with the late latch is in verify_shader_constants.py."""
import ctypes as C
import sys

import replay

FUNCTIONS = [("ps4-0133", "007faf90", "flare_depth_scale")]
CASES = 200000


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("light_flare_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/light_flare.cpp"])
        lib.probe_flares.argtypes, lib.probe_flares.restype = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)], C.c_uint64
        kinds = (C.c_uint64 * 4)()
        if bad := lib.probe_flares(mem.addr + 0x7faf90, CASES, kinds):
            raise AssertionError(f"flare_depth_scale case {bad - 1}")
        if min(kinds) < 100:
            raise AssertionError(f"kinds of answer not all met: {list(kinds)}")
        print(f"flare_depth_scale: {CASES} cases identical ({kinds[0]} as they are, {kinds[1]} smaller, {kinds[2]} larger, "
              f"{kinds[3]} without a depth or behind)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
