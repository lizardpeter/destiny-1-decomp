"""Oodle's threads, locks, events and clocks (external_libraries/oodle/platform_threads.cpp, 01275730..012760b0) against
the original (native replay, replay.py).

The console's import stubs are patched to the probe's stand-ins, which log every call; which calls fail is the case's
choice. The reconstruction must make the same calls with the same arguments, return the same and leave the objects and the
library's globals the same, stops (int 0x41) included. The overrides (P0113) must do with the PC's calls what the
original's calls mean: the same locks, counts, waits, stack, priority, name and handles, the same objects, the same time.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("01275730", "broadcast_lock_init"), ("01275780", "broadcast_lock_take"), ("01275790", "broadcast_lock_leave"),
    ("012757a0", "broadcast_lock_wake"), ("01275930", "ticks_init"), ("01275970", "process_time"),
    ("01275aa0", "thread_self_init"), ("01275ad0", "thread_self"), ("01275b00", "thread_create"),
    ("01275d20", "thread_entry"), ("01275d80", "thread_start"), ("01275da0", "thread_set_priority"),
    ("01275ef0", "thread_id"), ("01275fa0", "yield"), ("01275f00", "mutex_init"), ("01275f60", "mutex_lock"),
    ("01275f80", "mutex_unlock"), ("01275fc0", "event_init"), ("01275ff0", "event_wait"), ("012760a0", "event_clear"),
    ("012760b0", "event_set")]]
CASES = 4000
# the console's stubs in the probe's order, then strlen, memcpy and fprintf
STUBS = [0x012ab310, 0x012ab320, 0x012ab330, 0x012ab340, 0x012ab350, 0x012ab370, 0x012ac520, 0x012ab380, 0x012ab390,
         0x012ab3a0, 0x012ab3d0, 0x012ab3f0, 0x012ab400, 0x012abf70, 0x012ab440, 0x012ab430, 0x012ac4e0, 0x012ac4f0,
         0x012ac510, 0x012ac4c0, 0x012ac4d0, 0x012ac500, 0x012ac4b0, 0x012aac80, 0x012aaa60, 0x012abe80, 0x012aaa70,
         0x012ab500, 0x012ab510, 0x012ac4a0, 0x012ab2c0, 0x012ab2d0, 0x012ab130, 0x012ab110, 0x012ab120, 0x012aa810,
         0x012aa7c0, 0x01019e90]
GUARD, STDERR = 0x01a1f100, 0x01a1f1b8


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("oodle_threads_probe.cpp", tmp, [
            "external_libraries/oodle/platform_threads.cpp", "../enhanced/external_libraries/oodle/platform_threads.cpp"])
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
            struct.pack_into("<Q", mem.view, STDERR, 0x57de)
            lib.probe_start()
            checked = (C.c_uint64 * 2)()
            for which, (_, va, name) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
                bad = lib.probe_run(which, 41 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"Oodle's threading: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
