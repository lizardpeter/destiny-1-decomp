"""engine/memory/small_heap.cpp (Doug Lea's malloc in a piece of the engine's memory: allocate, resize, allocate aligned)
against the original (native replay, replay.py): random runs of 400 steps on heaps of 4 KB to 220 KB, the arena the same
byte for byte after each sixteenth and the heap's record after each; the same with blocks of megabytes; and single resizes and aligned allocations over random
memory. The enhanced overrides (P0119) do the same and set no errno.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000b5b60", "heap_alloc"), ("ps4-0133", "000b69e0", "heap_resize"),
             ("ps4-0133", "000b6b70", "heap_alloc_aligned")]
CASES = 500
PIECES = 20000
BIG = 200


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("small_heap_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/small_heap.cpp",
                                                          "../enhanced/evil/shared/engine/source/engine/memory/small_heap.cpp"])
        lib.probe_fn.restype = lib.probe_case.restype = C.c_uint64
        lib.probe_originals.argtypes = [C.c_uint64] * 3
        lib.probe_case.argtypes = [C.c_int, C.c_int, C.c_uint64, C.c_int, C.POINTER(C.c_uint64)]
        with replay.map_image(eboot) as mem:
            def patch(va, i): mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            for i, va in enumerate((0x12aaeb0, 0x69780, 0x12aa7c0, 0x12aa980)): patch(va, i)
            lib.probe_originals(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            failed = C.c_uint64()
            for case in range(CASES):
                for side in (0, 1):
                    if bad := lib.probe_case(0, side, case, 400, C.byref(failed)):
                        raise AssertionError(("heap", ("faithful", "enhanced")[side], case, "step", (bad - 1) // 3, (bad - 1) % 3))
            assert failed.value > CASES, "the heaps were never full"
            for case in range(BIG):
                for side in (0, 1):
                    if bad := lib.probe_case(3, side, case, 0, C.byref(failed)):
                        raise AssertionError(("big heap", ("faithful", "enhanced")[side], case, bad - 1))
            patch(0xb5b60, 4), patch(0xb6410, 5)
            for mode, name in ((1, "heap_resize"), (2, "heap_alloc_aligned")):
                for case in range(PIECES):
                    for side in (0, 1):
                        if bad := lib.probe_case(mode, side, case, 0, C.byref(failed)):
                            raise AssertionError((name, ("faithful", "enhanced")[side], case, bad - 1))
            print(f"small heap: {CASES} runs of 400 steps and {2 * PIECES} single calls identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
