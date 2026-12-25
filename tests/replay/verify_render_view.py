"""engine/gfx/render_view.cpp against the originals (native replay, replay.py), and the wider culling of its enhanced
overrides (P0147).

The callees are recorders: the original and the reconstruction must make the same calls with the same matrices, and
leave the view the same. A projection widened for the late latch must hold everything that is at the edge of the
picture after a turn, on each axis.
"""
import sys

import render_view_support as support
import replay

FUNCTIONS = [("ps4-0133", "00812d70", "render_view_final"), ("ps4-0133", "00813310", "view_matrices_from")]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = support.load(tmp)
        with replay.map_image(eboot) as mem:
            support.hook(mem, lib)
            support.check(lib, lib.probe_views(mem.addr + 0x812d70, mem.addr + 0x813310, 5, CASES), "render view")
            print(f"render_view_final, view_matrices_from: {CASES} cases identical; the wider culling holds the turns", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
