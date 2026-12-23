"""engine/memory/memory_start.cpp (the memory manager's start, its two heaps, its tidying) against the original (native
replay, replay.py): the same calls with the same contents in the same order, and the same globals at each of them, over
random sizes and answers. The enhanced overrides (P0119) do the same with the PC's mutexes in the slots.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000b3820", "memory_start"), ("ps4-0133", "000b4b30", "main_heap_make"),
             ("ps4-0133", "000b4c40", "scratch_heap_make"), ("ps4-0133", "000b41b0", "memory_tidy")]
CASES = 3000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("memory_start_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/memory_start.cpp",
                                                            "../enhanced/evil/shared/engine/source/engine/memory/memory_start.cpp"])
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_heap_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64, C.c_int, C.c_int, C.c_uint64]
        lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            def patch(va, to): mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", to) + b"\xff\xe0"
            i, fn = 0, C.c_uint64()
            while va := lib.probe_patch(i, C.byref(fn)):
                patch(va, fn.value)
                i += 1
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            text = lambda first: lib.probe_log(first).decode()
            for which in (1, 2, 3, 0):
                _, va, name = FUNCTIONS[which]
                if which == 0:
                    patch(0xb4b30, lib.probe_heap_hook(0)), patch(0xb4c40, lib.probe_heap_hook(1))
                for case in range(CASES):
                    if lib.probe_case(mem.addr + int(va, 16), which, 0, case):
                        raise AssertionError((name, case, text(1), text(0)))
                    lib.probe_case(mem.addr + int(va, 16), which, 1, case)
                    if re.sub(r"mutex \w+ 'cortex'", "made 'cortex'", text(1)) != text(0):
                        raise AssertionError((name, "enhanced", case, text(1), text(0)))
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
