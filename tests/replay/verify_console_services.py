"""engine/platform/console_services.cpp (Sony's NP Toolkit started and stopped, the console's store, its profile screen)
against the original (native replay, replay.py): the same calls with the same contents, and the same globals, over random
states and answers. The enhanced overrides (P0106) reach none of the three.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00294bb0", "toolkit_start"), ("ps4-0133", "00295430", "toolkit_stop"),
             ("ps4-0133", "002b53d0", "store_tick"), ("ps4-0133", "002b5620", "store_open"),
             ("ps4-0133", "002b5740", "store_open_code"), ("ps4-0133", "00b405a0", "profile_dialog_shutdown"),
             ("ps4-0133", "00b405c0", "console_dialogs_tick"), ("ps4-0133", "00b407f0", "profile_dialog_open")]
CASES = 5000
STARTS = 40  # of the toolkit: each clears its 128 MB


def check_enhanced(name, log):
    lines = log.splitlines()
    if name == "toolkit_start": assert len(lines) == 3 and re.match(r"pending \w+ 1, 1$", lines[0]), log
    elif name in ("toolkit_stop", "store_tick", "console_dialogs_tick"): assert len(lines) == 3, log
    elif name in ("store_open", "store_open_code"):
        assert len(lines) == 4 and lines[0].startswith("PC message 'The console's store isn't") and lines[3] == "store step 0 result 1 code 1", log
    elif name == "profile_dialog_shutdown": assert len(lines) == 4 and lines[0] == "unlisten image+aeb030", log
    else: assert len(lines) == 4 and lines[0] == "= ffffffff", log


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("console_services_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/console_services.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/console_services.cpp"], trap_native=True)
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            i, fn = 0, C.c_uint64()
            while va := lib.probe_patch(i, C.byref(fn)):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                i += 1
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            text = lambda b: b.decode(errors="replace")
            for which, (_, va, name) in enumerate(FUNCTIONS):
                cases = STARTS if name == "toolkit_start" else CASES
                for case in range(cases):
                    if lib.probe_faithful(mem.addr + int(va, 16), which, case):
                        raise AssertionError((name, case, text(lib.probe_log(1)), text(lib.probe_log(0))))
                for case in range(cases): check_enhanced(name, text(lib.probe_enhanced(which, case)))
                print(f"{name}: {cases} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
