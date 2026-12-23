"""engine/platform/clock.cpp (the engine's clocks 00068e50, 00068e80, 00069790, 000697a0, 00089bf0, 000696a0, 000696e0, 00069720 and its mutex
wrappers 000f3030..000f30d0, 000b2a50 / 000b2a60) against the original (native replay, replay.py).

The console kernel's import stubs are patched to the probe's stand-ins (counters near where ticks * 1000 wraps,
the console's and the host's frequencies, negative wall-clock parts; mutex calls failing at random; every call
logged): the original and the reconstruction must make the same calls, return the same and leave the slot,
the cached frequency and the global mutex slot the same. The enhanced overrides (P0076) are checked against
the original with every kernel call succeeding: the same results (clock_ms against the exact milliseconds,
B0224 fixed) and PC calls that mean what the console's did.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("00068e50", "clock_frequency_init"), ("00068e80", "clock_ticks"), ("00069790", "clock_frequency"),
    ("000697a0", "clock_ms"), ("00089bf0", "wall_clock_us"), ("000f3030", "mutex_create_recursive"),
    ("000f30a0", "mutex_destroy"), ("000f30b0", "mutex_lock"), ("000f30c0", "mutex_trylock"),
    ("000f30d0", "mutex_unlock"), ("000b2a50", "global_lock"), ("000b2a60", "global_unlock"),
    ("000696a0", "wall_clock_s"), ("000696e0", "wall_clock_s32"), ("00069720", "wall_clock_file_time")]]
CASES = 2000
GUARD = 0x01a1f100
# sceKernelGetTscFrequency, ReadTsc, ClockGettime, scePthreadMutexattrInit, MutexattrSettype, MutexInit,
# MutexattrDestroy, MutexDestroy, MutexLock, MutexTrylock, MutexUnlock, sceKernelGettimeofday (their stubs)
STUBS = [0x012aac80, 0x012aac90, 0x012aadd0, 0x012ab2c0, 0x012ab2d0, 0x012ab130, 0x012ab2e0, 0x012ab2f0,
         0x012ab110, 0x012ab300, 0x012ab120, 0x012aaca0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("platform_clock_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/clock.cpp",
                                                              "../enhanced/evil/shared/engine/source/engine/platform/clock.cpp"])
        lib.probe_fn.restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_set_original.argtypes = [C.c_int, C.c_uint64]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            checked = (C.c_uint64 * 2)()
            for which, (_, va, name) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
                bad = lib.probe_run(which, 76 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"platform clocks and mutexes: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
