"""engine/platform/program_start.cpp (the program's start and end, and its crash reports to the console) against the
original (native replay, replay.py): the same calls and arguments in the same order. The enhanced overrides (P0108) load
no library and install, remove and configure nothing of the console's.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00002120", "program_run"), ("ps4-0133", "000be7f0", "crash_handlers_install"),
             ("ps4-0133", "000be970", "crash_handlers_remove"), ("ps4-0133", "000c0cd0", "core_dump_configure")]
CASES = 1000
PATCHED = [0x000c41a0, 0x000813d0, 0x012aa830, 0x00592540, 0x000003a0, 0x00000e60, 0x000f7bd0, 0x000f7e70, 0x000f7b90,
           0x005929b0, 0x000013f0, 0x00000e40, 0x000c41d0, 0x000c0a30, 0x012ab220, 0x012ab240, 0x000ac690, 0x012ab270]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("program_start_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/program_start.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/program_start.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * len(FUNCTIONS))(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                shapes = set()
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    theirs = lib.probe_log(1).decode().splitlines()
                    shapes.add(len(theirs))
                    ours = lib.probe_enhanced(which, case).decode().splitlines()
                    if which == 0:  # everything else, in the same order
                        assert ours == [x for x in theirs if not x.startswith("sce")] and len(theirs) == len(ours) + 13, (ours, theirs)
                    else:
                        assert len(ours) == 1 and (which == 2 or ours[-1] == theirs[-1]), (name, case, ours)
                if which in (0, 3): assert len(shapes) == 2, shapes
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
