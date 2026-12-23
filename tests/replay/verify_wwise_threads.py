"""external_libraries/wwise/threads.cpp (Wwise's thread creation 0121db90, the stream manager's I/O thread 00f27d30 and
00f27dc0..00f28280, the audio thread 00f03290 / 00f032e0 / 00f03350 and the command queue it empties 00ebb960 / 00ebba90
/ 00ebc300 / 00ebc3a0) against the original (native replay, replay.py).

The console's threads, mutexes, condition variables and events are patched to the probe's stand-ins, which log each
call and change the state as other threads would while a thread waits. The original and the reconstruction must make the
same calls and leave the same memory. The enhanced overrides (P0115) call the probe's host threads and are checked by
meaning: the same locks, wake-ups, threads and state; what they do differently on purpose is checked for itself.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("0121db90", "thread_create"), ("00f27d30", "task_waits"), ("00f27dc0", "io_thread_start"),
    ("00f27f10", "io_thread_main"), ("00f27fd0", "io_thread_stop"), ("00f28090", "io_manual_add"),
    ("00f280d0", "io_manual_remove"), ("00f28100", "io_automatic_add"), ("00f28150", "io_automatic_remove"),
    ("00f28180", "io_memory_freed"), ("00f281e0", "io_transfer_ended"), ("00f28220", "io_wait_for_task"),
    ("00f28280", "io_task_done"), ("00f03290", "audio_thread_main"), ("00f032e0", "audio_thread_start"),
    ("00f03350", "audio_thread_stop"), ("00ebb960", "command_queue_create"), ("00ebba90", "command_queue_destroy"),
    ("00ebc300", "command_queue_end_batch"), ("00ebc3a0", "command_queue_put")]]
CASES = 3000
GUARD = 0x01a1f100
# the imports' stubs, then the engine's own functions, in probe_fn's order. (A function's own entry is patched only
# while another one runs.)
PATCHED = [0x012ab2c0, 0x012ab2d0, 0x012ab2e0, 0x012ab130, 0x012ab2f0, 0x012ab110, 0x012ab120, 0x012ab500, 0x012ab510,
           0x012ac0f0, 0x012ac100, 0x012abf30, 0x012abf40, 0x012abf50, 0x012abf60, 0x012ac120, 0x012ac0e0, 0x012ac110,
           0x012ab450, 0x012ab3d0, 0x012aaa00, 0x012ab3f0, 0x012ab400, 0x012abf70, 0x012ab410, 0x012abf80, 0x012abf90,
           0x012abfa0, 0x012ab420, 0x012ab430, 0x012ab440, 0x012ab350, 0x012ab360, 0x012ab380,
           0x000f5be0, 0x00f000f0, 0x00f03260, 0x00ebc4d0, 0x00ecaca0, 0x00084e50, 0x0121db90, 0x00ebc3a0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("wwise_threads_probe.cpp", tmp, [
            "external_libraries/wwise/threads.cpp",
            "../enhanced/external_libraries/wwise/threads.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_set_original.argtypes = [C.c_int, C.c_uint64]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            original = {va: bytes(mem[va:va + 12]) for va in PATCHED}
            checked = (C.c_uint64 * 2)()
            for which, (_, va, _name) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                for i, at in enumerate(PATCHED):
                    mem[at:at + 12] = (original[at] if at == int(va, 16) else
                                       b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0")
                bad = lib.probe_run(which, 90 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"Wwise threads: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
