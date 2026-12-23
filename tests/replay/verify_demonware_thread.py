"""external_libraries/demonware/platform_thread.cpp (DemonWare's threads, mutexes, semaphores and time) against the original
(native replay, replay.py): the same console calls, messages, results and objects over random states and failures. The
enhanced overrides (P0117) make the PC's calls instead, never the console's, and they must mean the same where every call
succeeds; what they do where the PC refuses, and their time, are checked for themselves.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("0123f440", "thread_create"), ("0123f480", "thread_join"), ("01228e30", "thread_main"), ("0123ea60", "mutex_create"),
    ("0123eb90", "mutex_lock"), ("0123ebf0", "mutex_unlock"), ("0123ec50", "mutex_destroy"), ("012aa440", "semaphore_create"),
    ("012aa4c0", "semaphore_destroy"), ("012aa4d0", "semaphore_signal"), ("012aa4e0", "semaphore_wait"),
    ("0123f750", "time_us"), ("0123f7f0", "time_ms"), ("0123f7e0", "sleep_ms"))]
CASES = 3000
# in the probe's order: scePthreadCreate, Join, Exit, MutexattrInit, Settype, MutexInit, Lock, Unlock, Destroy, the
# semaphores' create, delete, signal, wait, gettimeofday, usleep, DemonWare's log, fprintf
PATCHED = [0x012ab430, 0x012ab450, 0x012ab3e0, 0x012ab2c0, 0x012ab2d0, 0x012ab130, 0x012ab110, 0x012ab120, 0x012ab2f0,
           0x012ab310, 0x012ab320, 0x012ab330, 0x012ab340, 0x012aaca0, 0x012ab3b0, 0x0123f1b0, 0x01019e90]
TIMES = ("time_us", "time_ms")
CAN_BE_REFUSED = ("thread_create", "mutex_lock", "mutex_unlock", "semaphore_wait")


def check_time(lib):
    first, frequency, seconds = 1 << 40, 2_894_561_237, 1_766_500_000
    start = seconds * 10**6 + 123_456
    assert lib.probe_time(11, first, frequency, seconds, 123_456) == start
    pick = random.Random(7)
    for case in range(4000):
        passed = pick.choice((0, 1, frequency - 1, frequency, pick.randrange(frequency), pick.randrange(frequency * 86400 * 60)))
        want = start + passed * 10**6 // frequency
        wall = pick.randrange(1 << 31)  # (whatever the clock on the wall says by now)
        assert lib.probe_time(11, first + passed, frequency, wall, 5) == want, (case, passed)
        assert lib.probe_time(12, first + passed, frequency, wall, 5) == want // 1000 % 2**32, (case, passed)
    assert lib.probe_time(11, first - 1000, frequency, 5, 5) == start  # (another core's counter, a little behind)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("demonware_thread_probe.cpp", tmp, [
            "external_libraries/demonware/platform_thread.cpp", "../enhanced/external_libraries/demonware/platform_thread.cpp"], trap_native=True)
        lib.probe_fn.restype = lib.probe_time.restype = C.c_uint64
        lib.probe_faithful.argtypes = lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64, C.c_uint64]
        lib.probe_refused.argtypes = [C.c_int, C.c_uint64]
        lib.probe_time.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.c_int64, C.c_int64]
        lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a1f1b8, 0x57de)  # (the standard error stream)
            for which, (_, va, name) in enumerate(FUNCTIONS):
                original = mem.addr + int(va, 16)
                for case in range(CASES):
                    said = lib.probe_faithful(which, case, original)
                    assert not said, (name, case, lib.probe_log(0).decode(), lib.probe_log(1).decode())
                    if name in TIMES: continue
                    said = lib.probe_enhanced(which, case, original)
                    assert not said, (name, case, "enhanced", said, lib.probe_log(0).decode(), lib.probe_log(1).decode())
                    if name in CAN_BE_REFUSED: assert not lib.probe_refused(which, case), (name, case, "refused")
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)
            assert not lib.probe_join_nothing(), "a thread that did not start is joined"
            check_time(lib)
            print("time: only forwards, by the counter", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
