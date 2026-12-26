"""omaha/objects/object_draw.cpp (002dde50, 00354ef0, 00354d60, 00893df0) against the original (native replay,
replay.py), and the enhanced overrides (P0137: the world drawn between its last two ticks).

Faithful: random places (some of them no rotation at all, or not numbers), components with direct and virtual functions,
and frame memory; the same matrices, calls and memory. Enhanced, frame by frame beside a moving, turning object with 40
bones: from 5 ticks in a frame to 33 frames in a tick, root, bones and matrix are where they were one tick before the
frame's time; teleports, another object in the same place and objects not drawn for some ticks start at the newest
place; what the simulation asks for and the first-person root never change. Bone ranges (P0156) are also compared
bit for bit to requesting one bone at a time across irregular histories and tick wrap.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002dde50", "object_matrix"), ("ps4-0133", "00354ef0", "component_root"),
             ("ps4-0133", "00354d60", "component_bones"), ("ps4-0133", "00893df0", "skinned_extract_make")]
CASES = 100000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("object_draw_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/objects/object_draw.cpp",
            "../enhanced/evil/shared/engine/source/omaha/objects/object_draw.cpp"])
        for name in ("probe_place", "probe_allocate", "probe_faithful", "probe_enhanced", "probe_bones"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_uint64]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for va, fn in ((0x2ddbe0, lib.probe_place()), (0x76040, lib.probe_allocate())):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            # three constants the game sets at its start (read in the running game)
            struct.pack_into("<4f", mem.view, 0x01ac6320, *[struct.unpack("<f", struct.pack("<I", 0x38d1b717))[0]] * 4)
            struct.pack_into("<4f", mem.view, 0x01ac63d0, 2, 2, 2, 2)
            struct.pack_into("<4I", mem.view, 0x01ac6290, 0, 0xffffffff, 0, 0)
            original = (C.c_uint64 * 4)(*[mem.addr + int(va, 16) for _, va, _ in FUNCTIONS])
            bad = lib.probe_faithful(original, CASES)
            if bad:
                raise AssertionError(f"case {bad - 1}: " + lib.probe_report().decode())
            frames = lib.probe_enhanced()
            if not frames:
                raise AssertionError("enhanced: " + lib.probe_report().decode())
            bones = lib.probe_bones()
            if not bones:
                raise AssertionError("bone batches: " + lib.probe_report().decode())
            print(f"object_draw: {CASES} cases of four functions identical; enhanced: {frames} frames, one tick behind "
                  f"at any number of frames to a tick; {bones} bones match one-at-a-time", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
