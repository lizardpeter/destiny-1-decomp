"""omaha/camera/observer.cpp (observer_set_command, 008ef110) against the original (native replay, replay.py), and
its enhanced override (P0131: the first-person view between the last two ticks).

Faithful: random observers and commands; every byte of both, and the call, must be the same. Enhanced, frame by frame
beside the faithful function: with no earlier tick to come from, or at fraction 1, the position is the original's bit for
bit; from 3 ticks in a frame to 33 frames in a tick it goes forward by the frame's share every frame, one tick behind;
teleports, unit and camera changes, the follow camera, gaps, pauses, several ticks in a frame and a command handed
over twice are each checked. Nothing but the position may ever differ.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008ef110", "observer_set_command")]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("observer_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/camera/observer.cpp",
            "../enhanced/evil/shared/engine/source/omaha/camera/observer.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate([0x8ef1c0, 0x9236d0, 0xbd31e0]):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            checked = (C.c_uint64 * 4)()
            bad = lib.probe_run(mem.addr + 0x8ef110, 11, CASES, checked)
            if bad:
                raise AssertionError(f"observer_set_command case {bad - 1}: " + lib.probe_report().decode())
            print(f"observer_set_command: {checked[0]} cases faithful identical; enhanced: {checked[1]} frames with "
                  f"nothing to come from identical, {checked[2]} frames between ticks forward and even, {checked[3]} rates with "
                  "the special cases", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
