"""engine/frame/game_time.cpp (game_time_advance, 00591710) against the original (native replay, replay.py), and its
enhanced override (P0130: the ticks the elapsed time amounts to, not one for every frame).

Faithful: random game-time states, speeds (stopped, slow, fast, not a number), tick lengths in change, limits and
elapsed times; every output, every byte of both states and the number of calls must be the same. Enhanced: the
state and the count the original has for the elapsed time, cut to less than two ticks, which is also what the frame runs;
and a minute of uneven frames at 33 to 1000 a second runs 30 ticks for each second, never two in a frame, where the
original runs one for every frame. At 20 frames a second it runs 20, as the original does. What is
drawn between ticks (between_ticks.h) is behind the newest tick by the part of a tick still to come, and by nothing at 20.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00591710", "game_time_advance")]
CALLEES = [0x906f70, 0x93d580, 0x906e00, 0x9067e0, 0x1dad30, 0xb9f400, 0x93e0a0, 0x5938b0, 0x593890, 0x12ab480]
CASES = 400000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("game_time_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/frame/game_time.cpp",
            "../enhanced/evil/shared/engine/source/engine/frame/game_time.cpp"])
        lib.probe_fn.restype = lib.probe_faithful.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        lib.probe_minute.restype = C.c_int64
        lib.probe_minute.argtypes = [C.c_uint64, C.c_float, C.c_int, C.POINTER(C.c_int64)]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(CALLEES):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            counts = (C.c_uint64 * 4)()
            bad = lib.probe_faithful(mem.addr + 0x591710, CASES, counts)
            if bad:
                raise AssertionError(f"game_time_advance case {bad - 1}: " + lib.probe_report().decode())
            if min(counts) < CASES // 100:
                raise AssertionError(f"cases too uneven: {list(counts)}")
            empty = C.c_int64()
            for fps, least, most in ((20, 1190, 1210), (30, 1785, 1801), (33, 1797, 1801), (60, 1798, 1801), (120, 1798, 1801),
                                     (144, 1798, 1801), (240, 1798, 1801), (1000, 1798, 1801)):
                ticks = lib.probe_minute(mem.addr + 0x591710, fps, 1, C.byref(empty))
                if not least <= ticks <= most or (fps >= 60 and empty.value < 60 * (fps - 31) * 0.95):
                    raise AssertionError(f"{fps} frames a second: {ticks} ticks a minute, {empty.value} frames without")
            fast = lib.probe_minute(mem.addr + 0x591710, 120, 0, C.byref(empty))
            if not 7100 <= fast <= 7300:
                raise AssertionError(f"the original at 120 frames a second: {fast} ticks a minute")
            print(f"game_time_advance: {CASES} cases identical ({counts[0]} without a tick, {counts[1]} with one, "
                  f"{counts[2]} with more, {counts[3]} made one tick); enhanced: 1800 ticks a minute at 33 to 1000 "
                  f"frames a second (the original at 120: {fast})", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
