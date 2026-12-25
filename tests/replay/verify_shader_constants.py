"""engine/gfx/shader_constants.cpp (stage_bind, 0082bd10) against the original (native replay, replay.py), and what the
late latch (P0147) makes of a stage's constants.

The callees are recorders. Then, with the engine's own camera functions (00813320, 00813db0, 00831810) and a stand-in for
the expression machine that gives out the matrices the engine's programs use: each constant's polynomial, for a random
turn, must be what the same program gives for a camera that is turned that far.
"""
import ctypes as C
import sys

import render_view_support as support
import replay

FUNCTIONS = [("ps4-0133", "0082bd10", "stage_bind")]
CASES = 20000
CLOSE = 0.01  # of a constant's size, at turns of up to 0.12 radians on both axes (a product of two matrices is the worst)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = support.load(tmp)
        with replay.map_image(eboot) as mem:
            support.hook(mem, lib, keep=(0x813320,))
            support.check(lib, lib.probe_stages(mem.addr + 0x82bd10, 7, CASES), "shader constants")
            worst = C.c_double()
            support.check(lib, lib.probe_latch(9, CASES, C.byref(worst)), "late latch")
            if not worst.value < CLOSE:
                raise AssertionError(f"late latch: off by {worst.value:.2g} of a constant's size; " + lib.probe_report().decode())
            print(f"stage_bind: {CASES} cases identical; late latch: {CASES} turns within {worst.value:.2g} of a constant's size", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
