"""engine/platform/thread.cpp (the engine's semaphores 000f51c0..000f5280, events 000f5a80..000f5c00 and threads
000f7680..000f7e70) against the original (native replay, replay.py).

The console kernel's import stubs and the engine's operator new / delete stubs are patched to the probe's
stand-ins, which answer from the case's seed (handles, failures) and log every call: the original and the
reconstruction must make the same calls, return the same and leave the objects, the thread-local slot and
the outside thread record the same. The enhanced overrides (P0075) are checked against the original with every
kernel call succeeding: the same objects, results and slot, and PC calls that mean what the console's did
(counts, timeouts, wait modes, stack, priority, name, the objects touched).
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("000f51c0", "semaphore_create"), ("000f5210", "semaphore_destroy"), ("000f5220", "semaphore_signal"),
    ("000f5240", "semaphore_wait"), ("000f5280", "semaphore_wait_ms"), ("000f5a80", "event_create"),
    ("000f5ad0", "event_destroy"), ("000f5b00", "event_wait"), ("000f5b60", "event_wait_ms"),
    ("000f5be0", "event_set"), ("000f5c00", "event_reset"), ("000f7680", "thread_yield"),
    ("000f7690", "thread_sleep_ms"), ("000f7b90", "thread_set_priority"), ("000f7bd0", "thread_current"),
    ("000f7c30", "thread_current_id"), ("000f7c50", "thread_entry"), ("000f7c90", "thread_create"),
    ("000f7db0", "thread_resume"), ("000f7dc0", "thread_destroy"), ("000f7df0", "thread_join"),
    ("000f7e10", "thread_join_checked"), ("000f7e40", "thread_set_name"), ("000f7e70", "thread_set_core")]]
CASES = 600
GUARD = 0x01a1f100
# the kernel's stubs in the probe's order (create / delete / signal / wait semaphore, create / delete / wait /
# set / clear event flag, yield, usleep, setprio, self, exit, attr init / setstacksize / setinheritsched /
# setschedparam, create, attr destroy, join, rename, setaffinity), then operator new and delete
STUBS = [0x012ab310, 0x012ab320, 0x012ab330, 0x012ab340, 0x012ab350, 0x012ab360, 0x012ab370, 0x012ab380,
         0x012ab390, 0x012ab3a0, 0x012ab3b0, 0x012ab3c0, 0x012ab3d0, 0x012ab3e0, 0x012ab3f0, 0x012ab400,
         0x012ab410, 0x012ab420, 0x012ab430, 0x012ab440, 0x012ab450, 0x012ab460, 0x012ab470, 0x012aacb0,
         0x012aaa40]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("platform_thread_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/thread.cpp",
                                                               "../enhanced/evil/shared/engine/source/engine/platform/thread.cpp"])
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
                bad = lib.probe_run(which, 73 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"platform threading: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
