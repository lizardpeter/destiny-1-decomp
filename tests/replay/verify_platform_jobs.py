"""engine/platform/jobs.cpp, the job system's queues, workers and waits, against the original (native replay, replay.py).

Both run on the same job manager, filled at random, with the engine's functions they call patched to the probe's stand-ins: the
same calls with the same arguments, the same result and every byte of the manager and its queues the same. Then the
original's and the reconstruction's halves of a queue share it from four threads.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("000fa750", "job_queue_pop"), ("000faac0", "job_steal"), ("000fad30", "job_worker_run"), ("000fb750", "job_wait"),
    ("000fb860", "job_run_pending"), ("000fb8b0", "job_wait_asleep"), ("000fcee0", "job_threads_start"),
    ("000fe110", "job_slot_take"), ("000fe700", "job_workers_wake"), ("000fe910", "job_worker_sleep"),
    ("000fe950", "job_workers_signal"), ("000fe9f0", "job_ready"), ("000fec00", "job_finished"),
    ("000fefd0", "job_released_drain"), ("000ff490", "job_wait_for"), ("0100c790", "job_wakes_signal")]]
CASES = 1500
GUARD = 0x01a1f100


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("platform_jobs_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/jobs.cpp"])
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64]
        lib.probe_together.restype = C.c_uint64
        lib.probe_together.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_function.restype = C.c_uint32
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                assert lib.probe_function(which) == int(va, 16), name
                bad = lib.probe_run(which, 91 + which, CASES)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            if lib.probe_together(5, 100000):
                raise AssertionError("jobs lost or taken twice with the original and the reconstruction on one queue")
            print(f"platform jobs: {len(FUNCTIONS)} functions, {CASES} cases each identical; 200000 jobs through shared queues", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
