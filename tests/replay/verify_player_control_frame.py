"""omaha/player_control/player_control_frame.cpp (00929ef0, 00591b80) against the original (native replay, replay.py), and
the enhanced overrides (P0138: during player control the length of a tick is that of what it is run for; P0240: it is run
for every pass of a frame, each with its share of the real time, one tick and its own input).

Random times (some not a number), tick counts, players, views and cameras: the same calls with the same arguments, faithful
and enhanced. In the enhanced one's call of 0091ee90, 00591b80 answers the seconds that call was given; anywhere else, and
in the original, the game time's tick length.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00929ef0", "player_control_frame"), ("ps4-0133", "00591b80", "tick_length")]
CASES = 100000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("player_control_frame_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/player_control/player_control_frame.cpp",
            "../enhanced/evil/shared/engine/source/omaha/player_control/player_control_frame.cpp"])
        lib.probe_fn.restype = lib.probe_time.restype = lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate([0x9230f0, 0x9236f0, 0x923720, 0x8e37b0, 0x591b60, 0x91ee90]):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x026bc880, lib.probe_time())
            on_ticks = C.c_uint64()
            bad = lib.probe_run(mem.addr + 0x929ef0, mem.addr + 0x591b80, CASES, C.byref(on_ticks))
            if bad:
                raise AssertionError(f"case {bad - 1}:\n" + lib.probe_report().decode())
            if on_ticks.value < CASES // 50:
                raise AssertionError(f"only {on_ticks.value} cases with a camera on ticks")
            print(f"player_control_frame, tick_length: {CASES} cases identical ({on_ticks.value} with a camera that moves with "
                  "the simulation); enhanced: the frame's length during player control", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
