"""engine/gfx/frame_memory.cpp (the frames' packet and visibility memory and the guards around it) against the original
(native replay, replay.py): the same calls with the same contents, and the same globals. The enhanced overrides (P0119)
make the same calls too, with the PC's page protection meaning what the console's did.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007ebc40", "frame_memory_init"), ("ps4-0133", "007eced0", "frame_guards_lift")]
CASES = 5000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("frame_memory_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/frame_memory.cpp",
                                                            "../enhanced/evil/shared/engine/source/engine/gfx/frame_memory.cpp"])
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_case.argtypes = [C.c_uint64, C.c_int, C.c_int, C.c_uint64]
        lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            i, fn = 0, C.c_uint64()
            while va := lib.probe_patch(i, C.byref(fn)):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                i += 1
            for which, (_, va, name) in enumerate(FUNCTIONS):
                for case in range(CASES):
                    for side in (0, 1):
                        if lib.probe_case(mem.addr + int(va, 16), which, side, case):
                            raise AssertionError((name, ("faithful", "enhanced")[side], case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
