"""omaha/camera/camera_stage.cpp against the original (native replay, replay.py), and its enhanced override (P0135).

The callees of cameras_update (004cca40) are hooked to recorders. Both sides must make the same calls with the same
arguments and leave the same state; the enhanced one too when the frame is as long as the tick (the console), and
when it has no length. At other lengths it must differ in nothing but the seconds it passes on: the frame's, up to
1/15 s. Then the property: over a second of frames the cameras get a second, at any frame and tick rate.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "004cca40", "cameras_update")]
HOOKS = [0x591b80, 0x8e3290, 0x8efab0, 0x3ccc70, 0x3cd750, 0x3cd7b0, 0x3cd580, 0x3cd400]
CASES = 20000


def bits(f):
    return struct.unpack("<I", struct.pack("<f", f))[0]


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("camera_stage_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/camera/camera_stage.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/camera/camera_stage.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_float, C.c_int32, C.c_void_p, C.c_uint32]
        lib.recon.argtypes = [C.c_int, C.c_float]
        orig = C.CFUNCTYPE(None, C.c_float)(mem.addr + 0x4cca40)
        for i, va in enumerate(HOOKS):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
        guard = C.c_uint64(0x5151)
        raw = (C.c_uint8 * 0x200)()
        put = lambda va, fmt, *v: struct.pack_into("<" + fmt, mem.view, va, *v)
        put(0x01a1f100, "Q", C.addressof(guard)), put(0x026afa20, "Q", C.addressof(raw))
        put(0x026afa40, "I", 0x1234567)
        log = (C.c_uint64 * 64)()

        def run(side, tick, frame, active, before, after):
            raw[0:3] = before
            lib.probe_case(tick, active, C.addressof(raw), after)
            orig(frame) if side == "original" else lib.recon(side, frame)
            return list(log[:lib.probe_log(log)]), bytes(raw)

        rng, changes = random.Random(31), 0
        for case in range(CASES):
            tick = rng.choice((1 / 30, 1 / 60, 1 / 120, 0.005))
            frame = rng.choice((tick, 0.0, 1 / 144, 1 / 40, 0.0625, 0.07, 0.4))
            rest = (rng.randrange(2), bytes(rng.randrange(2) for _ in range(3)), rng.choice((0, 1, 0x100, 0x101, 0x10000, 0x10101)))
            a, b, c = (run(side, tick, frame, *rest) for side in ("original", 0, 1))
            assert a == b, (case, a[0], b[0])
            want = tick if frame in (tick, 0.0) else min(frame, 1 / 15)
            calls = list(a[0])
            assert calls[1] == calls[4] == bits(tick)
            calls[1] = calls[4] = bits(want)
            assert (calls, a[1]) == c, (case, "enhanced", tick, frame, calls, c[0])
            changes += len(a[0]) > 9

        def second(side, fps, tps):
            total = 0.0
            for _ in range(fps):
                calls = run(side, 1 / tps, 1 / fps, 0, b"\1\0\0", 1)[0]
                total += struct.unpack("<f", struct.pack("<I", calls[4]))[0]
            return total

        for fps in (20, 30, 60, 144, 240):
            for tps in (30, 60, 120):
                assert abs(second(1, fps, tps) - 1) < 1e-4, (fps, tps)
        assert abs(second("original", 144, 30) - 4.8) < 1e-3
        print(f"cameras_update: {CASES} cases identical ({changes} change the effect), enhanced too but for the seconds "
              f"passed on; a second of 144 frames at 30 ticks: the original's cameras get "
              f"{second('original', 144, 30):.2f} s, the enhanced one's {second(1, 144, 30):.2f} s", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
