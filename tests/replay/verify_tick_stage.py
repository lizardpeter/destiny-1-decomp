"""engine/frame/tick_stage.cpp (tick_begin_stage, 0074bb00, and tick_end_stage, 0074ce50) against the original (native replay, replay.py), and its
enhanced override (P0130: the tick's effects advance by a tick's length, not the frame's; P0227: the menus' 3D objects
only in a frame's last pass; P0240: the player controlled in every pass, not in a frame's first alone).

All 90 functions they call are recorders. Random frame times (none, not a number), flags, answers and a first call of
its static: the same calls with the same arguments in the same order, and the same state after. The enhanced one: the
same, but the four effects are given the game time's seconds per tick, and 00acd6e0 is left out before the last pass.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0074bb00", "tick_begin_stage"), ("ps4-0133", "0074ce50", "tick_end_stage")]
CASES = 40000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("tick_stage_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/frame/tick_stage.cpp",
            "../enhanced/evil/shared/engine/source/engine/frame/tick_stage.cpp"])
        lib.probe_fn.restype = lib.probe_run.restype = C.c_uint64
        lib.probe_va.restype = C.c_uint32
        lib.probe_begin.restype = C.c_uint64
        lib.probe_begin.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i in range(lib.probe_count()):
                va = lib.probe_va(i)
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            counts = (C.c_uint64 * 2)()
            bad = lib.probe_begin(mem.addr + 0x74bb00, CASES, counts)
            if bad:
                raise AssertionError(f"tick_begin_stage case {bad - 1}: " + lib.probe_report().decode())
            if min(counts) < CASES // 20:
                raise AssertionError(f"only {list(counts)} cases with a tick in it, with controls in a further pass")
            print(f"tick_begin_stage: {CASES} cases identical ({counts[0]} that simulate), enhanced the same but for the "
                  f"player's controls in further passes ({counts[1]})", flush=True)
            ticked = C.c_uint64()
            bad = lib.probe_run(mem.addr + 0x74ce50, CASES, C.byref(ticked))
            if bad:
                raise AssertionError(f"tick_end_stage case {bad - 1}: " + lib.probe_report().decode())
            if ticked.value < CASES // 20:
                raise AssertionError(f"only {ticked.value} cases with a full tick")
            print(f"tick_end_stage: {CASES} cases identical ({ticked.value} with the tick's effects), faithful and "
                  "enhanced", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
