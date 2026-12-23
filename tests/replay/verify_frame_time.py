"""engine/frame/frame_time.cpp (frame_time_publish, 00591d40) against the original (native replay, replay.py), and its
enhanced override (P0139: a frame's further passes don't move the counter that work is shared out by).

Random frame infos in both kinds of pool, clocks (backwards, ten seconds and more), passes left, answers of the game time
(no tick to several) and a stopped clock: the same frame infos, published times, flags and calls. The enhanced one: the
same, and the counter one lower for a further pass. And what work done in the first pass sees of that counter: with one to five
passes to a frame both an even and an odd one; with the original, at an even number of passes, always the same.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00591d40", "frame_time_publish")]
CASES = 200000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("frame_time_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/frame/frame_time.cpp",
            "../enhanced/evil/shared/engine/source/engine/frame/frame_time.cpp"])
        lib.probe_fn.restype = lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_seen.argtypes = [C.c_uint64, C.c_int, C.c_int]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate([0x1490, 0xb9ff20, 0x591710]):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            counts = (C.c_uint64 * 2)()
            bad = lib.probe_run(mem.addr + 0x591d40, CASES, counts)
            if bad:
                raise AssertionError(f"frame_time_publish case {bad - 1}: " + lib.probe_report().decode())
            for passes in range(1, 6):
                if lib.probe_seen(mem.addr + 0x591d40, passes, 1) != 3:
                    raise AssertionError(f"{passes} passes: work of the first one starves")
            if lib.probe_seen(mem.addr + 0x591d40, 1, 0) != 3 or lib.probe_seen(mem.addr + 0x591d40, 2, 0) == 3:
                raise AssertionError("the original doesn't starve as described")
            print(f"frame_time_publish: {CASES} cases identical ({counts[1]} of them a further pass); enhanced: work shared "
                  "out between frames gets its turn at one to five passes a frame", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
