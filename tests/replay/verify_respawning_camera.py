"""omaha/camera/respawning_camera.cpp against the original (native replay, replay.py), and its enhanced override
(P0136).

The callees of c_respawning_camera's update (008f7730) are hooked to recorders; its virtual function, the unit,
object and tag tables are the probe's. Each case randomises the camera, the watched unit (none, living, not), what
it carries, the player's input, a saved film and the limits. Both sides must make the same calls with the same
arguments and leave the same camera and result; the enhanced one too for the console's frame of one tick. Then the
property: behind a view that has turned and moved, the camera's angle and offset are the same after every 30th of a
second at 30, 60, 120 and 240 frames a second, whatever the tick.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008f7730", "respawning_camera_update")]
HOOKS = [0x8f8260, 0x4cbcc0, 0x6ed9f0, 0x90bc0, 0x8f67a0, 0x90c20, 0xa8ad0, 0x8f26e0, 0x2faed0, 0x591b80, 0xbcf8a0, 0x6ed8f0,
         0x72050, 0xbcee10, 0x906f70, 0x93d580, 0x8f94d0, 0xbcf2a0, 0xbceb00, 0xbcefb0, 0x945900, 0x8de9d0, 0x928560,
         0x527390, 0x928590, 0x928670, 0x12aaf40, 0x527330, 0x5278d0, 0x527860, 0x5275c0, 0x8ef1c0]
CASES = 30000


class Case(C.Structure):
    _fields_ = [(n, C.c_int32) for n in ("watched", "tag", "target", "seat", "player", "busy", "film", "own", "object")]
    _fields_ += [("film_speed", C.c_float), ("tick", C.c_float)]


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("respawning_camera_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/camera/respawning_camera.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/camera/respawning_camera.cpp"])
        for name in ("probe_hook", "probe_units", "probe_objects", "probe_table_ptr", "probe_vector"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_functions.argtypes = [C.c_void_p]
        lib.probe_case.argtypes = [C.c_uint64, C.c_void_p, C.c_int32, C.c_int32, C.c_float, C.c_int32]
        sig = [C.c_float, C.c_void_p, C.c_int32, C.c_void_p]
        lib.recon.argtypes = [C.c_int] + sig
        orig = C.CFUNCTYPE(None, *sig)(mem.addr + 0x8f7730)
        for i, va in enumerate(HOOKS):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
        guard = C.c_uint64(0x5151)
        put = lambda va, fmt, *v: struct.pack_into("<" + fmt, mem.view, va, *v)
        put(0x01a1f100, "Q", C.addressof(guard)), put(0x01a238a0, "Q", lib.probe_table_ptr())
        put(0x01905100, "Q", lib.probe_vector())
        put(0x02692228, "Q", lib.probe_objects()), put(0x02692230, "I", 0x80)
        put(0x026897f8, "Q", lib.probe_units()), put(0x02689800, "I", 0x80), put(0x02689818, "i", -1)
        raw = C.create_string_buffer(0x400)
        cam = (C.addressof(raw) + 15) & ~15
        res = cam + 0x100
        log = (C.c_uint32 * 1024)()

        def run(side, seconds, camera, view, *case):
            C.memmove(cam, camera, 0x100)
            lib.probe_functions(cam)
            C.memset(res, 0x20, 0x200)
            lib.probe_case(case[0], C.byref(case[1]), *case[2:])
            orig(seconds, cam, view, res) if side == "original" else lib.recon(side, seconds, cam, view, res)
            return list(log[:lib.probe_log(log)]), C.string_at(cam, 0x100), C.string_at(res, 0x200)

        rng, seen, nan = random.Random(37), [0, 0], float("nan")
        for n in range(CASES):
            camera = bytearray(rng.randbytes(0x100))
            struct.pack_into("<3f", camera, 0x58, *(rng.uniform(-4, 4) for _ in range(3)))
            struct.pack_into("<5f", camera, 0x74, rng.uniform(-3, 3), rng.uniform(-2, 2), rng.choice((0.0, 2.5, nan)),
                             *(rng.choice((0.0, 0.0, 0.1)) for _ in range(2)))
            struct.pack_into("<i", camera, 0x64, rng.choice((-1, 0, 2)))
            camera[0x6c] = rng.randrange(3) == 0
            struct.pack_into("<i", camera, 0x70, rng.choice((-1, 3)))
            tick = rng.choice((1 / 30, 1 / 60, 1 / 120))
            case = Case(rng.choice((-1, 0, 1, 2, 3, 1, 2)), rng.choice((-1, 0, 0)), rng.choice((-1, 0, 2)), rng.choice((-1, 3)),
                        rng.choice((-1, 0)), rng.randrange(4) == 0, rng.randrange(3) == 0, rng.randrange(2),
                        rng.choice((-1, 0, 1)), rng.choice((1.0, 1.0, 0.5)), tick)
            rest = (rng.getrandbits(64), case, rng.randrange(3) != 0, rng.randrange(3) != 0, rng.choice((0.0, -1.0, 5.0, 40.0, 500.0)), 0)
            seconds = rng.choice((tick, 0.0, 1 / 144, 1 / 15))
            a, b = (run(side, seconds, bytes(camera), 1, *rest) for side in ("original", 0))
            assert a == b, (n, [i for i in range(3) if a[i] != b[i]], a[0][:40], b[0][:40],
                            [hex(i) for i in range(0x100) if a[1][i] != b[1][i]], [hex(i) for i in range(0x200) if a[2][i] != b[2][i]][:9])
            case.tick = 1 / 30
            a, b = (run(side, 1 / 30, bytes(camera), 1, *rest) for side in ("original", 1))
            assert a == b, (n, "enhanced")
            if len(a[0]) > 1:
                seen[2 not in a[0][:2] and a[0][1] != 2] += 1

        def path(side, fps, tps):
            camera = bytearray(0x100)
            camera[0x64:0x68] = struct.pack("<i", 2)
            state, out = bytes(camera), []
            case = Case(1, 0, 2, -1, -1, 0, 0, 0, 0, 1.0, 1 / tps)
            for frame in range(fps):
                state = run(side, 1 / fps, state, 0, 7, case, 1, 1, 6.0, 1)[1]
                if (frame + 1) % (fps // 30) == 0:
                    out.append(struct.unpack_from("<f", state, 0x74) + struct.unpack_from("<f", state, 0x58))
            return out

        console = path("original", 30, 30)
        assert abs(console[0][0] - 0.0375) < 1e-6 and abs(console[0][1] - 0.2) < 1e-6 and console[-1][1] > 5.9
        for fps in (30, 60, 120, 240):
            for tps in (30, 60, 120):
                got = path(1, fps, tps)
                assert all(abs(x - y) < 1e-4 for a, b in zip(got, console) for x, y in zip(a, b)), (fps, tps, got[:3], console[:3])
        fast = path("original", 120, 30)
        assert fast[0][0] > 0.14 and fast[0][1] > 0.79
        print(f"respawning_camera_update: {CASES} cases identical ({seen[0]} behind a view, {seen[1]} around a unit), enhanced "
              f"too at the console's frame; after 1/30 s the view has turned {console[0][0]:.4f} and moved {console[0][1]:.2f}, "
              f"the original's at 120 frames {fast[0][0]:.4f} and {fast[0][1]:.2f}, enhanced {path(1, 120, 30)[0][0]:.4f} and "
              f"{path(1, 120, 30)[0][1]:.2f}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
