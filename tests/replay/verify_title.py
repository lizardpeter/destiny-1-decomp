"""engine/platform/title.cpp (what the engine tells the console's network platform about itself, and its tick) against the
original (native replay, replay.py): the same calls with the same contents, and the same globals, over random settings and
answers. The enhanced overrides (P0119) call nothing and change nothing.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002962a0", "title_setup"), ("ps4-0133", "002c1010", "platform_tick")]
CASES = 3000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("title_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/title.cpp",
                                                     "../enhanced/evil/shared/engine/source/engine/platform/title.cpp"])
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_case.argtypes = [C.c_uint64, C.c_int, C.c_int, C.c_uint64]
        lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            i, fn = 0, C.c_uint64()
            while va := lib.probe_patch(i, C.byref(fn)):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                i += 1
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            text = lambda first: lib.probe_log(first).decode(errors="replace")
            for which, (_, va, name) in enumerate(FUNCTIONS):
                for case in range(CASES):
                    if lib.probe_case(mem.addr + int(va, 16), which, 0, case):
                        raise AssertionError((name, case, text(1), text(0)))
                    lib.probe_case(mem.addr + int(va, 16), which, 1, case)
                    lines = text(0).splitlines()
                    assert lines[0] == lines[-1] and lines[1:-1] == (["= 1"] if which == 0 else []), text(0)
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
