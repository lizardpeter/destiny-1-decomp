"""engine/platform/crash_report.cpp (the header of a crash report, its core_dump_info.txt) against the original (native
replay, replay.py): the same calls with the same contents, the same header and name, over random crashes, dates (whole,
broken and none) and answers. The enhanced overrides (P0120) do the same with the PC's address and clock.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0009c3d0", "report_header_fill"), ("ps4-0133", "000c0820", "core_dump_info_write")]
CASES = 6000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("crash_report_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/crash_report.cpp",
                                                            "../enhanced/evil/shared/engine/source/engine/platform/crash_report.cpp"])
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
            names = [b"kind%d" % k for k in range(8)]  # (the upload types' texts are pointers the loader fills in)
            texts = [C.create_string_buffer(n) for n in names]
            for k, t in enumerate(texts): struct.pack_into("<Q", mem.view, 0x01904dd0 + 8 * k, C.addressof(t))
            text = lambda first: lib.probe_log(first).decode(errors="replace")
            for which, (_, va, name) in enumerate(FUNCTIONS):
                offline = 0
                for case in range(CASES):
                    if lib.probe_case(mem.addr + int(va, 16), which, 0, case):
                        raise AssertionError((name, case, text(1), text(0)))
                    if lib.probe_case(mem.addr + int(va, 16), which, 1, case):
                        raise AssertionError((name, "enhanced", case, text(1), text(0)))
                    if which == 0:
                        assert re.search(r"  secureIP = 0\.0\.0\.0\n", text(0)), text(0)
                        offline += "  insecureIP = 0.0.0.0\n" in text(0)
                assert which or CASES / 4 < offline < CASES / 2, offline
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
