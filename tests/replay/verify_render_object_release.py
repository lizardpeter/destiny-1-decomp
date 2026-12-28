"""engine/gfx/render_object_release.cpp (008046a0, 00803cc0) against the original (native replay, replay.py), and its
enhanced overrides (P0226: once a frame, not once a tick).

The game's own list functions run on the ring's real memory; the feature renderers are recorders. Random releases (also
more than a list holds), frees and moves of the ring: the same objects freed in the same order, the same memory after.
Enhanced: in frames of 1 to 12 ticks, what a frame gives up is freed at the start of the next, never within it (the
faithful ones fail that, which shows the check can).
"""
import ctypes as C
import sys

import replay

FUNCTIONS = [("ps4-0133", "008046a0", "free_released_render_objects"),
             ("ps4-0133", "00803cc0", "advance_released_render_objects")]
CASES = 5000
FRAMES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("render_object_release_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/gfx/render_object_release.cpp",
            "../enhanced/evil/shared/engine/source/engine/gfx/render_object_release.cpp"])
        lib.probe_run.restype = lib.probe_frames.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_frames.argtypes = [C.c_int, C.c_uint64]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            freed = C.c_uint64()
            bad = lib.probe_run(mem.addr + 0x8046a0, mem.addr + 0x803cc0, CASES, C.byref(freed))
            if bad:
                raise AssertionError(f"render object release case {bad - 1}: " + lib.probe_report().decode())
            if freed.value < CASES:
                raise AssertionError(f"only {freed.value} objects freed")
            print(f"render object release: {CASES} cases identical ({freed.value} objects freed)", flush=True)
            if not lib.probe_frames(0, FRAMES):
                raise AssertionError("the faithful ones should free within a frame of several ticks")
            wrong = lib.probe_frames(1, FRAMES)
            if wrong:
                raise AssertionError(f"enhanced: {wrong} ticks freed the wrong objects")
            print(f"render object release, enhanced: {FRAMES} frames of 1 to 12 ticks, freed a frame later", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
