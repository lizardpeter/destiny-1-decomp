"""Compare stored and linked pose ranges, plus complete world pose jobs. Add --bench to time jobs."""
import ctypes as C
from statistics import median
import struct
import sys

import replay
from verify_bone_chain import setup

CASES = 20_000
FUNCTIONS = [("ps4-0133", "0031d290", "stored_bones"), ("ps4-0133", "0031cb10", "linked_bones"),
             ("ps4-0133", "0031dad0", "linked_local_bones"), ("ps4-0133", "0031d520", "stored_world_job"),
             ("ps4-0133", "0031d9a0", "stored_local_job")]
PATH = "evil/shared/engine/source/omaha/animation/stored_bones.cpp"


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        chain = PATH.replace("stored_bones", "bone_chain")
        lib = replay.build("stored_bones_probe.cpp", tmp, [PATH, "../enhanced/" + PATH, chain, "../enhanced/" + chain])
        # Bind the original copy thunk to the host memcpy in this isolated image.
        struct.pack_into("<Q", image.view, 0x01a20120, C.cast(C.CDLL(None).memcpy, C.c_void_p).value)
        lib.check_copies.argtypes = []
        lib.check_copies.restype = C.c_bool
        if not lib.check_copies():
            raise AssertionError("local transform copy or alignment mismatch")
        lib.check_stored.argtypes = [C.c_uint]
        lib.check_stored.restype = C.c_char_p
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0)
        if error := lib.check_stored(500):
            raise AssertionError("zero mask: " + error.decode())
        setup(image)
        if error := lib.check_stored(CASES):
            raise AssertionError(error.decode())
        print(f"stored and linked: {CASES:,} ranges and 500 zero-mask cases per provider")
        lib.stored_jobs.argtypes = [C.c_int, C.c_uint, C.c_uint, C.POINTER(C.c_uint64)]
        lib.stored_jobs.restype = C.c_bool
        for count in (40, 108):
            if not lib.stored_jobs(count, 500, 0, None):
                raise AssertionError(f"job mismatch at {count} bones")
        print("1,000 complete three-range jobs matched both implementations")
        jobs = lib.alternating_jobs
        jobs.argtypes = [C.c_bool, C.c_uint, C.c_uint, C.c_int, C.c_uint, C.POINTER(C.c_uint64)]
        jobs.restype = C.c_char_p
        for local in (False, True):
            if error := jobs(local, 1000, 0, 0, 0, None):
                raise AssertionError(error.decode())
        print("2,000 local and world jobs with alternating stored and skeleton ranges matched")
        if bench:
            samples, repeats = 51, 200
            times = (C.c_uint64 * (2 * samples))()
            for count in (8, 25, 40, 108):
                if not lib.stored_jobs(count, samples, repeats, times):
                    raise AssertionError(f"timed job mismatch at {count} bones")
                old, new = times[samples:], times[:samples]
                ratio = median(a / b for a, b in zip(old, new))
                print(f"job {count} bones: {median(old)/repeats:.1f} / {median(new)/repeats:.1f} ns {ratio:.3f}x")
            lib.time_local.argtypes = [C.c_uint] * 4 + [C.POINTER(C.c_uint64)]
            lib.time_local.restype = C.c_bool
            for count in (8, 25, 40, 108):
                for mode, label in ((0, "copy"), (2, "forward"), (3, "attachment")):
                    if not lib.time_local(count, mode, samples, repeats, times):
                        raise AssertionError(f"local mismatch at {count} bones")
                    old, new = times[samples:], times[:samples]
                    ratio = median(a / b for a, b in zip(old, new))
                    print(f"{label} {count}: {median(old)/repeats:.1f} / {median(new)/repeats:.1f} ns {ratio:.3f}x")
            for local, name in ((False, "world"), (True, "local")):
                for count in (40, 108):
                    for mode, label in ((0, "plain"), (2, "forward"), (3, "attached")):
                        if error := jobs(local, samples, repeats, count, mode, times):
                            raise AssertionError(error.decode())
                        old, new = times[samples:], times[:samples]
                        ratio = median(a / b for a, b in zip(old, new))
                        print(f"alternating {name} {count} {label}: {median(old)/repeats:.1f} / "
                              f"{median(new)/repeats:.1f} ns {ratio:.3f}x")


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
