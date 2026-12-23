"""omaha/camera/dead_camera.cpp against the original (native replay, replay.py), and its enhanced override (P0133).

The callees of c_dead_camera's update (008e1330) are hooked to recorders, its virtual functions, tag and object
tables are the probe's. Each case randomises the camera (with and without a body, a killer, a position and a
target so far), what the callees return and the tag. Both sides must make the same calls with the same arguments
and leave the same camera and result; the enhanced one too, at the console's frame lengths. Then the property: a
camera following a body that has moved is at the same place after every 30th of a second, whether frames come 30,
60, 120 or 240 times a second, while the original's at 120 is far ahead.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008e1330", "dead_camera_update")]
HOOKS = [0x526f80, 0x8f2610, 0x71f60, 0x72050, 0x2dd940, 0x2dd860, 0xbcf4a0, 0x133a80, 0x99f80, 0x90bc0, 0x90c20,
         0xa8ad0, 0x8ef1c0]
CASES = 20000
CONSOLE_FRAMES = (1 / 30, 0.033366, 33366 * 1e-6)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("dead_camera_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/camera/dead_camera.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/camera/dead_camera.cpp"])
        for name in ("probe_hook", "probe_objects", "probe_units", "probe_table_ptr", "probe_vector"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_functions.argtypes = [C.c_void_p]
        lib.probe_case.argtypes = [C.c_uint64] + [C.c_int32] * 4
        lib.probe_point.argtypes = [C.c_float]
        lib.recon.argtypes = [C.c_int, C.c_float, C.c_void_p, C.c_void_p]
        orig = C.CFUNCTYPE(None, C.c_float, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x8e1330)
        for i, va in enumerate(HOOKS):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
        guard = C.c_uint64(0x5151)
        put = lambda va, fmt, *v: struct.pack_into("<" + fmt, mem.view, va, *v)
        put(0x01a1f100, "Q", C.addressof(guard))
        put(0x01a238a0, "Q", lib.probe_table_ptr())
        put(0x01905100, "Q", lib.probe_vector())
        put(0x0273c0e0, "4f", 2.0, 3.0, 4.0, 5.0)
        put(0x02692228, "Q", lib.probe_objects()), put(0x02692230, "I", 0x100)
        put(0x026897f8, "Q", lib.probe_units()), put(0x02689800, "I", 0xc20), put(0x02689818, "i", -1)
        raw = C.create_string_buffer(0x400)
        cam = (C.addressof(raw) + 15) & ~15
        res = cam + 0x100
        log = (C.c_uint64 * 512)()

        def run(side, seconds, camera):
            C.memmove(cam, camera, 0x100)
            lib.probe_functions(cam)
            C.memset(res, 0x20, 0x200)
            orig(seconds, cam, None, res) if side == "original" else lib.recon(side, seconds, cam, res)
            n = lib.probe_log(log)
            return list(log[:n]), C.string_at(cam, 0x100), C.string_at(res, 0x200)

        rng, stayed = random.Random(19), 0
        for case in range(CASES):
            camera = bytearray(rng.randbytes(0x100))
            struct.pack_into("<4f", camera, 0x60, *(rng.uniform(-9, 9) for _ in range(4)))
            struct.pack_into("<4f", camera, 0x80, *(rng.uniform(-9, 9) for _ in range(4)))
            struct.pack_into("<5f", camera, 0xa0, *(rng.uniform(-2, 2) for _ in range(5)))
            struct.pack_into("<f", camera, 0xb0, rng.choice((0.0, 0.0, 0.3, 5.0)))
            camera[0x70], camera[0x90], camera[0xc0] = (rng.randrange(2) for _ in range(3))
            killer = rng.choice(((-1, -1), (1, 1), (7, 1), (-1, 2)))
            struct.pack_into("<ii", camera, 0xb8, *killer)
            values = (rng.getrandbits(64), rng.choice((-1, 0, 1, 2, 3)), rng.randrange(9), rng.randrange(4) == 0,
                      rng.choice((-1, 0, 1, 2)))
            for enhanced in (0, 1):
                seconds = rng.choice(CONSOLE_FRAMES + (() if enhanced else (0.0, 1 / 144, 0.1)))
                lib.probe_case(*values)
                a = run("original", seconds, bytes(camera))
                lib.probe_case(*values)
                b = run(enhanced, seconds, bytes(camera))
                assert a == b, (case, enhanced, seconds, [i for i in range(3) if a[i] != b[i]],
                                [hex(i) for i in range(0x100) if a[1][i] != b[1][i]],
                                [hex(i) for i in range(0x200) if a[2][i] != b[2][i]][:8])
            stayed += a[1][0xc0] and not camera[0xc0]

        def path(side, rate):
            """x of a camera at 0 following a body that jumps to 10, every 30th of a second"""
            camera = bytearray(0x100)
            struct.pack_into("<ii", camera, 0xb8, -1, -1)
            camera[0x70] = 1
            state, xs = bytes(camera), []
            for frame in range(rate):
                lib.probe_case(5, 1, -1, 0, -1)
                lib.probe_point(10.0)
                state = run(side, 1 / rate, state)[1]
                if (frame + 1) % (rate // 30) == 0:
                    xs.append(struct.unpack_from("<f", state, 0x60)[0])
            return xs

        # (the probe's seed 5 leaves the body in sight: the camera follows it)
        console = path("original", 30)
        assert 0.99 < console[0] < 1.01 and console[-1] > 9
        for rate in (30, 60, 120, 240):
            xs = path(1, rate)
            assert max(abs(x - y) for x, y in zip(xs, console)) < 1e-3, (rate, xs[:4], console[:4])
        ahead = path("original", 120)
        assert ahead[0] > 3
        print(f"dead_camera_update: {CASES} cases identical, enhanced too at the console's frames ({stayed} stay where "
              f"the view is); after 1/30 s of 10 m to go: {console[0]:.2f} m at 30 frames a second, the original at 120 "
              f"{ahead[0]:.2f} m, enhanced {path(1, 120)[0]:.2f} m", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
