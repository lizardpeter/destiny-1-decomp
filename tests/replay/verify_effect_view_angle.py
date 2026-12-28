"""omaha/camera/effect_view_angle.cpp (set_effect_view_angle, 006c0250) against the original (native replay, replay.py),
and its enhanced override (P0228: scaled by the field of view setting).

Any 32 bits as the angle: the same record after. Enhanced: the original's result with the setting at the console's 72
degrees; at another, sprinting (72 to 77 degrees) starts at the setting and widens it by the same share, no angle (0)
stays none, and nothing is wider than the engine's 150 degrees.
"""
import ctypes as C
import math
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "006c0250", "set_effect_view_angle")]
CASES = 20000
SIZE = 0x120


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("effect_view_angle_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/camera/effect_view_angle.cpp",
            "../enhanced/evil/shared/engine/source/omaha/camera/effect_view_angle.cpp"])
        lib.probe_set.argtypes = [C.c_int, C.c_float, C.c_float, C.c_void_p]
        orig = C.CFUNCTYPE(None, C.c_float, C.c_void_p)(mem.addr + 0x6c0250)
        rng = random.Random(228)

        def run(call, seed):
            view = C.create_string_buffer(seed, SIZE)
            call(view)
            return view.raw

        for case in range(CASES):
            seed = rng.randbytes(SIZE)
            angle = struct.unpack("<f", struct.pack("<I", rng.getrandbits(32)))[0]
            if math.isnan(angle):  # (its bits don't survive Python's own floats)
                continue
            want = run(lambda v: orig(angle, v), seed)
            for enhanced in (0, 1):
                if run(lambda v: lib.probe_set(enhanced, 72.0, angle, v), seed) != want:
                    raise AssertionError(f"set_effect_view_angle case {case}, enhanced {enhanced}, angle {angle}")

        def degrees(setting, angle):
            raw = run(lambda v: lib.probe_set(1, setting, math.radians(angle), v), bytes(SIZE))
            return math.degrees(struct.unpack_from("<f", raw, 0x100)[0])

        for setting in (55, 72, 90, 105, 120):
            for angle, want in ((72, setting), (77, setting * 77 / 72), (0, 0), (140, min(150, setting * 140 / 72))):
                if abs(degrees(setting, angle) - want) > 1e-3:
                    raise AssertionError(f"setting {setting}: {angle} gave {degrees(setting, angle)}, not {want}")
    print(f"set_effect_view_angle: {CASES} cases identical, enhanced: scaled at 5 settings", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
