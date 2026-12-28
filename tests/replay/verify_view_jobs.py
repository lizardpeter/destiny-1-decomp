"""engine/gfx/view_jobs.cpp (the blocks for the jobs that draw a frame's views, emptied for the next) against the original
(native replay, replay.py): the same memory, globals and calls. The enhanced override (P0220) clears only the blocks that
were filled and must leave the same.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00811860", "view_jobs_frame_begin")]
CASES = 420


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("view_jobs_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/view_jobs.cpp",
                                                         "../enhanced/evil/shared/engine/source/engine/gfx/view_jobs.cpp"])
        lib.probe_context.restype = lib.probe_memset.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64]
        with replay.map_image(eboot) as mem:
            for va, fn in ((0x7e3a00, lib.probe_context()), (0x12aa980, lib.probe_memset())):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn) + b"\xff\xe0"
            for case in range(CASES):
                if wrong := lib.probe_case(mem.addr + 0x811860, case):
                    raise AssertionError(("view_jobs_frame_begin", case, "faithful, enhanced: bits of", wrong))
    print(f"view_jobs_frame_begin: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
