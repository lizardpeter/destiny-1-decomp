"""engine/platform/sign_in_screen.cpp (the sign-in screen's wait for the console's online service) against the original
(native replay, replay.py): the same calls and screen over random steps and answers. The enhanced override (P0105) asks
the PC and never the console.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0079f850", "sign_in_wait_tick")]
CASES = 40000
PATCHED = [0x000694d0, 0x012aac40, 0x012ab590, 0x012aabf0, 0x0078eab0, 0x00b405f0, 0x00245c30, 0x002949c0, 0x00784e50]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("sign_in_screen_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/sign_in_screen.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/sign_in_screen.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            paths = set()
            for case in range(CASES):
                if lib.probe_faithful(mem.addr + 0x0079f850, case):
                    raise AssertionError((case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                paths.add(" ".join(x.split(" until")[0] for x in lib.probe_log(0).decode().splitlines()))
            for case in range(CASES):
                log = lib.probe_enhanced(case).decode()
                assert "console: " not in log, log
                was, *did, now = log.splitlines()
                step, until, late, after = int(was.split()[1]), int(was.split()[3]), was.endswith("late 1"), now.split()
                did = [x for x in did if x != "clock"]
                online = "PC online 1" in did
                moved = (int(after[1]), int(after[3]))
                if step == 0: assert moved == ((7, 30000) if online else (8, until)) and len(did) == 1, log
                elif step == 7: assert did == ["event c"] and moved == ((8 if late else 7), until), log
                elif step == 8: assert did[1:] == [f"failed 19 {0x87 if online else 0x86:x}"] and moved == (8, until), log
                else: assert not did and moved == (step, until), log
            print(f"sign_in_wait_tick: {CASES} cases identical ({len(paths)} paths), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
