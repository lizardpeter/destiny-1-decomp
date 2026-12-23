"""engine/platform/demonware_start.cpp (DemonWare started with the game's settings) against the original (native replay,
replay.py): the same calls with the same contents, and the transport's settings the same byte for byte when it starts,
over random settings, addresses and answers. The enhanced override (P0120) does the same with the PC's address, and with
none when there is no network. Not run: the two places where the original ends the program (INT 0x41: no memory, or no room
to register the transport).
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002eaae0", "demonware_start")]
CASES = 8000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("demonware_start_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/demonware_start.cpp",
                                                               "../enhanced/evil/shared/engine/source/engine/platform/demonware_start.cpp"])
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_case.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            i, fn = 0, C.c_uint64()
            while va := lib.probe_patch(i, C.byref(fn)):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                i += 1
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            text = lambda first: lib.probe_log(first).decode(errors="replace")
            online = 0
            for case in range(CASES):
                if lib.probe_case(mem.addr + 0x2eaae0, 0, case): raise AssertionError((case, text(1), text(0)))
                lib.probe_case(mem.addr + 0x2eaae0, 1, case)
                first, ours = text(1), text(0)
                if lib.probe_online():  # the same but for the question
                    online += 1
                    if re.sub(r"info 14\npton 2 'ip \w+'\n", "network\n", first) != ours: raise AssertionError(("enhanced", case, first, ours))
                else:  # no address of its own is added, and nothing is asked of the console
                    assert "network\n" in ours and "info" not in ours and "pton" not in ours and "address" not in ours.split("start ")[0].replace("local address", ""), ours
            assert CASES / 3 < online < CASES * 3 / 4, online
            print(f"demonware_start: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
