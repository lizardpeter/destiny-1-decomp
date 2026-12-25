"""omaha/player_control/view_facing.cpp (view_facing, 00920240) against the original (native replay, replay.py),
and its enhanced override (P0083, P0147).

The two callees are recorders; the facing snapshot is the probe's. The original and the reconstruction must
make the same calls. The enhanced function must make them with the mouse motion that came in since the frame's
input added, scaled as the frame's look was, on each axis whose look came out as asked, and exactly the
original's otherwise (no motion, no mouse look this frame, another slot's, a limited axis, a pitch near the pole).
What it leaves for the GPU's late latch (P0147) is checked too: which camera it is for, the mouse's totals, and how far
that camera may still turn.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00920240", "view_facing")]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("view_facing_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/player_control/view_facing.cpp",
            "../enhanced/evil/shared/engine/source/omaha/player_control/view_facing.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate([0x9236b0, 0x914460]):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            checked = (C.c_uint64 * 2)()
            bad = lib.probe_run(mem.addr + 0x920240, 11, CASES, checked)
            if bad:
                raise AssertionError(f"view_facing case {bad - 1}: " + lib.probe_report().decode())
            print(f"view_facing: {checked[0]} cases faithful identical; enhanced checked, {checked[1]} with late "
                  "mouse look", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
