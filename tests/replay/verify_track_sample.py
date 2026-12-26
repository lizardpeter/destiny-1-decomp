"""Compare float and packed track samplers through the game dispatchers. Add --bench for paired timings."""
import ctypes as C
import mmap
from statistics import median
import struct
import sys

import replay

CASES = 20_000
FUNCTIONS = [("ps4-0133", "001ccb50", "sample_pose_ranges"), ("ps4-0133", "001ccdc0", "sample_pose_lists"),
             ("ps4-0133", "001cc370", "sample_packed_ranges"), ("ps4-0133", "001cc550", "sample_packed_lists"),
             ("ps4-0133", "001cb6d0", "sample_uniform_ranges"), ("ps4-0133", "001cb870", "sample_uniform_lists"),
             ("ps4-0133", "001cbeb0", "sample_packed_rotation"), ("ps4-0133", "001cc100", "sample_packed_position"),
             ("ps4-0133", "001cb270", "sample_uniform_rotation"), ("ps4-0133", "001cb450", "sample_uniform_position"),
             ("ps4-0133", "001ca0e0", "sample_curve_ranges"), ("ps4-0133", "001ca210", "sample_curve_lists"),
             ("ps4-0133", "001c9e60", "sample_curve_scale"), ("ps4-0133", "001c9aa0", "sample_curve_rotation"),
             ("ps4-0133", "001c9c90", "sample_curve_position"), ("ps4-0133", "001ca960", "locate_curve_segment")]
PATH = "evil/shared/engine/source/omaha/animation/track_sample.cpp"


def dispatch(lib, image, target, bench, encoding=0):
    va = int(FUNCTIONS[target][1], 16)
    site = slice(va, va + 14)
    original = bytes(image.view[site])
    redirects = [original]
    for enhanced in (False, True):
        entry = lib.track_entry(target, enhanced)
        if not entry:
            raise AssertionError("missing or duplicate track entry")
        redirects.append(struct.pack("<BBIQ", 0xff, 0x25, 0, entry))
    buf = C.create_string_buffer(258 * 32)
    try:
        for n in (1, 8, 40, 108, 255):
            for rotation in (False, True):
                repeats = (25_000 if target >= 10 else 250_000) // n if bench else 0
                times = [[], [], []]
                expected = None
                for i in range(11 if bench else 1):
                    for variant in ((0, 1, 2) if not i % 2 else (2, 1, 0)):
                        image.view[site] = redirects[variant]
                        elapsed = lib.time_tracks(target, n, rotation, repeats, buf, encoding)
                        if expected is None:
                            expected = buf.raw
                        elif expected != buf.raw:
                            raise AssertionError(f"dispatch {target} {variant} {n} rotation={rotation}")
                        times[variant].append(elapsed)
                if bench:
                    label = "rotation" if rotation else "all"
                    if target >= 10:
                        label += (" mixed", " dense", " cubic")[encoding]
                    ns = " / ".join(f"{median(t)/repeats:.1f}" for t in times)
                    ratio = median(a / b for a, b in zip(times[0], times[2]))
                    print(f"{FUNCTIONS[target][2]} {n} {label} original / faithful / AVX2 {ns} ns {ratio:.3f}x")
    finally:
        image.view[site] = original


def check_boundary(lib):
    lib.check_last_position.argtypes = [C.c_void_p] * 3
    lib.check_last_position.restype = C.c_bool
    lib.check_curve_boundary.argtypes = [C.c_void_p] * 3
    lib.check_curve_boundary.restype = C.c_bool
    page = mmap.PAGESIZE
    protect = C.CDLL(None, use_errno=True).mprotect
    protect.argtypes = [C.c_void_p, C.c_size_t, C.c_int]
    with mmap.mmap(-1, page * 6) as block:
        base = C.addressof(C.c_char.from_buffer(block))
        ends = [base + page * i for i in (1, 3, 5)]
        for end in ends:
            if protect(end, page, 0):
                raise OSError(C.get_errno(), "guard page")
        if not lib.check_last_position(ends[0] - 6, ends[1] - 12, ends[2] - 12):
            raise AssertionError("final compressed position mismatch")
        if not lib.check_curve_boundary(*ends):
            raise AssertionError("curve guard page mismatch")


def main(eboot, bench=False):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("track_sample_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        guard = C.c_uint64(0x54616773)
        struct.pack_into("<Q", image.view, 0x01a1f100, C.addressof(guard))
        lib.check_tracks.argtypes = [C.c_uint]
        lib.check_tracks.restype = C.c_char_p
        lib.track_entry.argtypes = [C.c_uint, C.c_bool]
        lib.track_entry.restype = C.c_void_p
        lib.time_tracks.argtypes = [C.c_uint, C.c_uint, C.c_bool, C.c_uint, C.c_void_p, C.c_uint]
        lib.time_tracks.restype = C.c_uint64
        for w, xyz, n in ((0, 0, 500), (0x7fffffff, 1, 500), (0xffffffff, 0xffffffff, CASES)):
            struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, w)
            struct.pack_into("<4I", image.view, 0x01ac62f0, xyz, xyz, xyz, 0)
            if error := lib.check_tracks(n):
                raise AssertionError(f"masks {w:x}/{xyz:x} " + error.decode())
        print(f"pose formats 0–3, helper entries and segment search matched {CASES:,} cases and 1,000 alternate masks apiece")
        check_boundary(lib)
        for target in (10, 11):
            for encoding in range(3):
                dispatch(lib, image, target, bench, encoding)
        for target in range(6):
            dispatch(lib, image, target, bench)


if __name__ == "__main__":
    main(sys.argv[1], "--bench" in sys.argv[2:])
