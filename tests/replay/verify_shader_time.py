"""engine/frame/shader_time.cpp (shader_time, 0082f460) against the original (native replay, replay.py), and its enhanced
override (P0141: the shaders' time is the drawn frame's).

Random ticks, tick rates, frame numbers, with and without a game running, by ticks and by frames: every field the same. (The
one object the original makes the first time is taken as made: its reader follows a pointer that a new one doesn't
have.) The override: a minute at 60, 120 and 144 frames and 30 and 60 ticks a second, across the end of each period: every step
from one frame to the next is the frame's length, where the original's is a tick or nothing.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0082f460", "shader_time")]
CASES = 200000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("shader_time_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/frame/shader_time.cpp",
            "../enhanced/evil/shared/engine/source/engine/frame/shader_time.cpp"])
        lib.probe_fn.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_int]
        lib.probe_report.restype = C.c_char_p
        lib.probe_steps.restype = C.c_float
        lib.probe_steps.argtypes = [C.c_int, C.c_float, C.c_int, C.c_float, C.c_uint32, C.c_int]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate([0x906e00, 0x12aa7d0, 0x12aa7e0, 0x12ab480, 0x23fd10]):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            bad = lib.probe_run(mem.addr + 0x82f460, CASES)
            if bad:
                raise AssertionError(f"shader_time case {bad - 1}: " + lib.probe_report().decode())
            for rate in (30, 60):
                for fps in (60, 120, 144):
                    for which, period in enumerate((28800, 420, 1, 28800)):
                        start = period * rate - 15 * rate if period > 60 else 12345
                        worst = lib.probe_steps(which, period, rate, fps, start, 1)
                        if worst > (0.004 if period > 1000 else 1e-4):  # (a float at 28,800 s has steps of 0.002)
                            raise AssertionError(f"{rate} ticks, {fps} frames, time {which}: a step off by {worst} s")
            if lib.probe_steps(1, 420, 30, 120, 12000, 0) < 0.02:
                raise AssertionError("the original doesn't step as described")
        print(f"shader_time: {CASES} cases identical; enhanced: the same step for every frame at 60 to 144 a second", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
