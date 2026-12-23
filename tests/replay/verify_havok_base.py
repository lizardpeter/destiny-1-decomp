"""external_libraries/havok/base.cpp (Havok's clock, and the end of its objects that hold a critical section) against the
original (native replay, replay.py): the same calls in the same order and the same objects over random ones, the mutex's
failure included. The overrides (P0112) do the same with the PC's mutex, and give the PC's clock.
"""
import ctypes as C
import sys

import replay

FUNCTIONS = [("ps4-0133", "00c35430", "free_list_allocator_destroy"), ("ps4-0133", "00c388e0", "solver_allocator_destroy"),
             ("ps4-0133", "00c38950", "solver_allocator_destroy_2"), ("ps4-0133", "00c3bd20", "job_queue_destroy"),
             ("ps4-0133", "00c390c0", "clock_ticks"), ("ps4-0133", "00c390d0", "clock_frequency")]
CASES = 4000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("havok_base_probe.cpp", tmp, [
            "external_libraries/havok/base.cpp", "../enhanced/external_libraries/havok/base.cpp"], trap_native=True)
        lib.probe_ends.argtypes = [C.c_int, C.c_uint64]
        lib.probe_ends.restype = C.c_uint64
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot):
            lib.probe_setup()
            for which, (_, _, name) in enumerate(FUNCTIONS[:4]):
                if bad := lib.probe_ends(which, CASES):
                    raise AssertionError(f"{name} case {bad - 1}:\n" + lib.probe_report().decode())
            assert not (r := lib.probe_clock()), ("the clock", r)
            print(f"Havok's base: {len(FUNCTIONS)} functions, {CASES} cases of each end identical, the overrides checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
