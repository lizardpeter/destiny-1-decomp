"""omaha/main/tick_constants.h (P0140): the shipped code's constants for 30 ticks a second at other tick rates, on the original's
machine code (native replay, replay.py). Also count_tick (00591ba0) and set_current_tick (00591700).

The table is put into the mapped image as d1-native does. At 30 nothing changes but the two waits that count frames and what steps by a
fixed length in every drawn frame (P0142: the cloth, an effect): that is the frame's, at most the original's; the code that asks
for the cloth's step gets the same. At 60, 90,
120, 240 and 960 (where the 8-bit numbers no longer fit and their blocks move out):
- every block with a number runs, before and after, for 0 to 320 thirtieths of a second: the same comparison's answer for the
  same time, the same time added;
- every factor leaves the same after a second;
- every countdown goes down on a 1/30 s step only, and goes on in the right place with the right register;
- 009187e0's timer (a byte) runs as long as at 30, up to its 127/30 s, and never less than two ticks;
- the animation action's ticks add up however the time is divided into updates.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00591ba0", "count_tick"), ("ps4-0133", "00591700", "set_current_tick")]
MOST = 320
BELOW, AT_MOST = 1, 2


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("tick_constants_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/frame/game_time.cpp",
            "../enhanced/evil/shared/engine/source/omaha/main/tick_constants.cpp"])
        lib.probe_install.restype = lib.probe_report.restype = C.c_char_p
        lib.probe_lrintf.restype = C.c_uint64
        lib.probe_frame_length.restype = lib.probe_loaded_length.restype = C.c_float
        lib.probe_frame_length.argtypes = [C.c_float]
        lib.probe_factor.restype = C.c_double
        lib.probe_value.restype = C.c_float
        lib.probe_steps.argtypes = [C.c_int, C.c_float, C.c_int]
        lib.probe_timer.argtypes = [C.c_uint64, C.c_float, C.c_int, C.c_int]
        counts, factors, calls, downs = (lib.probe_entries(i) for i in range(4))

        def answers(scale):
            out = (C.c_int64 * (counts * MOST))()
            lib.probe_counts(scale, MOST, out)
            return [out[i * MOST:(i + 1) * MOST] for i in range(counts)]

        def lrintf(mem):
            mem[0x12ab480:0x12ab48c] = b"\x48\xb8" + struct.pack("<Q", lib.probe_lrintf()) + b"\xff\xe0"

        with replay.map_image(eboot) as mem:
            lrintf(mem)
            clean = bytes(mem[0:0x18d4394])
            time = (C.c_uint32 * 8)()
            struct.pack_into("<Q", mem.view, 0x26bc880, C.addressof(time))
            for tick in (0, 1, 77, 0x7fffffff, -1):
                mem.function(0x591700, None, C.c_int32)(tick)
                if list(time) != [0, 0, 0, tick & 0xffffffff, 0, 0, 0, 0]:
                    raise AssertionError("00591700 isn't what set_current_tick says")
                given = (C.c_uint32 * 4)(1, 2, 0x3d088889, 7)
                mem.function(0x591ba0, None, C.c_void_p)(C.addressof(given))
                original = list(time)
                time[3], time[4], time[5] = tick & 0xffffffff, 0, 0
                lib.probe_count_tick(given)
                if original != list(time) or original != [0, 0, 0, (tick + 1) & 0xffffffff, 0x3d088889, 7, 0, 0]:
                    raise AssertionError("00591ba0 isn't what count_tick says")
                time[4], time[5] = 0, 0
            console = answers(1)
            for i in range(counts):  # the table's reading of a comparison is the jump that follows it
                end = lib.probe_count_block(i) + lib.probe_count_size(i)
                end += {0x72eadf: 5, 0x1b21bc: 2}.get(lib.probe_count_block(i), 0)  # (a move in between)
                code = mem[end + 1] - 0x10 if mem[end] == 0x0f else mem[end]
                if lib.probe_count_use(i) != {0x7c: BELOW, 0x7f: AT_MOST}.get(code if lib.probe_count_use(i) else 0, 0):
                    raise AssertionError(f"block {lib.probe_count_block(i):08x} is followed by {code:02x}")
            if any(lib.probe_is_keep(i) != (lib.probe_value(i) > 0.5) for i in range(factors)):
                raise AssertionError("a factor of the wrong kind")
            left = [lib.probe_factor(i, 30) for i in range(factors)]
            timers = [i / 60 + 1 / 300 for i in range(0, 300, 7)]
            fn = mem.addr + 0x9187e0
            held = [lib.probe_timer(fn, s, 30, 0) for s in timers]
            if lib.probe_install(30):
                raise AssertionError("not installed at 30")
            now = bytes(mem[0:0x18d4394])
            changed = {i & ~15 for i in range(len(now)) if now[i] != clean[i]} if now != clean else set()
            if changed != {0x796440, 0x797f50, 0x797f60, 0x84dc70, 0x1660790, 0x7f2580, 0x7f2590, 0x7f98f0}:
                raise AssertionError(f"at 30 ticks something else changed: {sorted(map(hex, changed))}")

            for frame, cloth in ((1 / 30, 0.0333), (1 / 60, 1 / 60), (1 / 144, 1 / 144), (0.1, 0.0333), (0, 1e-4)):
                got = lib.probe_frame_length(frame)
                if abs(got - cloth) > 1e-7 or any(lib.probe_loaded_length(i) != got for i in (0, 1)) or not (
                        abs(lib.probe_loaded_length(2) - got) < 5e-5):
                    raise AssertionError(f"a frame of {frame} s: the cloth steps {got} s")

        for rate in (60, 90, 120, 240, 960):
            k = rate // 30
            with replay.map_image(eboot) as mem:
                lrintf(mem)
                error = lib.probe_install(rate)
                if error:
                    raise AssertionError(f"{rate}: {error.decode()}")
                for i, (was, is_) in enumerate(zip(console, answers(k))):
                    want = was if lib.probe_count_use(i) else [n * k for n in was]
                    if want != is_:
                        t = next(t for t in range(MOST) if want[t] != is_[t])
                        raise AssertionError(f"{rate}: block {lib.probe_count_block(i):08x} after {t}/30 s: {is_[t]}, not {want[t]}")
                for i in range(factors):
                    if abs(lib.probe_factor(i, rate) - left[i]) > 2e-4:
                        raise AssertionError(f"{rate}: factor {i}: {lib.probe_factor(i, rate)}, not {left[i]}")
                for i in range(downs):
                    for count in (1, 5, 100):
                        after = C.c_int()
                        for step in (0, 1):
                            if lib.probe_countdown(i, step, count, C.byref(after)) or after.value != count - step:
                                raise AssertionError(f"{rate}: countdown {i}, step {step}: {count} became {after.value}")
                for start in range(k):
                    for s, was in zip(timers, held):
                        ticks = lib.probe_timer(mem.addr + 0x9187e0, s, rate, 1000 * k + start)
                        if not (was - 1) * k < ticks <= max(was, 2) * k:
                            raise AssertionError(f"{rate}: a timer of {s:.3f} s: {ticks} ticks, {was} at 30")
                if lib.probe_steps(rate, 0, 0) != 300:
                    raise AssertionError(f"{rate}: {lib.probe_steps(rate, 0, 0)} steps in ten seconds")
                if lib.probe_elapsed(0x3806cb, rate * 10) != 300:
                    raise AssertionError(f"{rate}: the animation action's ticks don't add up")
        for fps in (30, 60, 144, 240):
            n = lib.probe_steps(120, fps, 1)
            if not 298 <= n <= 301:
                raise AssertionError(f"{fps} frames a second: {n} steps in ten seconds")
        print(f"tick constants: {counts} numbers, {factors} factors, {calls} calls and {downs} countdowns keep their time at 60 "
              "to 960 ticks a second, unchanged at 30", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
