"""omaha/animation/melee_recover_action.cpp against the original (native replay, replay.py), and its enhanced
override (P0134).

The callees of c_action_impl_melee_recover's update (00382d40) are hooked to recorders; the tag table and the object
table are the test's. Both sides, and the enhanced one at 30 ticks a second, must make the same calls, return the
same and leave the same action, unit data and objects. Then the property: the weight of the attack's motion is the
same after each 30th of a second at 30, 60 and 120 ticks a second.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00382d40", "melee_recover_update")]
HOOKS = [0x3b5060, 0x057f80, 0x67b520, 0x67df30, 0x6294d0, 0x6274e0, 0x67e2e0, 0x3b5130, 0x9067e0]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("melee_recover_action_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/animation/melee_recover_action.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/animation/melee_recover_action.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_float, C.c_int32, C.c_int32, C.c_int32]
        lib.recon.argtypes = [C.c_int, C.c_void_p, C.c_void_p]
        orig = C.CFUNCTYPE(C.c_uint32, C.c_void_p, C.c_void_p, C.c_void_p)(mem.addr + 0x382d40)
        for i, va in enumerate(HOOKS):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
        guard = C.c_uint64(0x5151)
        raw = (C.c_uint8 * 0x1000)()  # +0 action, +0x100 context, +0x200 tag table, +0x300 two tags, +0x700 objects
        base = C.addressof(raw)
        table = C.c_uint64(base + 0x200)
        put = lambda va, fmt, *v: struct.pack_into("<" + fmt, mem.view, va, *v)
        put(0x01a1f100, "Q", C.addressof(guard)), put(0x01a238a0, "Q", C.addressof(table))
        put(0x02692228, "Q", base + 0x700), put(0x02692230, "I", 0x40)
        log = (C.c_uint64 * 64)()

        def run(side, state, *case):
            raw[:] = state
            lib.probe_case(*case)
            r = orig(None, base + 0x100, base) if side == "original" else lib.recon(side, base + 0x100, base)
            return r & 0xff, list(log[:lib.probe_log(log)]), bytes(raw)

        def state(rng, weight, blending, unit):
            s = bytearray(rng.randbytes(0x1000))
            struct.pack_into("<i", s, 0, unit)
            s[0xa1] = blending
            struct.pack_into("<f", s, 0xa4, weight)
            struct.pack_into("<QQ", s, 0x210, base + 0x300, 0), struct.pack_into("<Ii", s, 0x230, 0x200, -1)
            for tag in (0x300, 0x500):
                struct.pack_into("<Q", s, tag + 8, 0)
                struct.pack_into("<I", s, tag + 0x2c, rng.choice((0, 5, 0x2003)))
            return bytes(s)

        rng, over = random.Random(23), 0
        for case in range(CASES):
            s = state(rng, rng.choice((1.0, 0.8, 0.2, 0.1, 0.0, -0.0, rng.random())), rng.randrange(2), rng.choice((0, 1, 1, -1)))
            values = (rng.choice((1 / 30, 1 / 60, 0.0)), rng.choice((0, 1, 7)), rng.randrange(2), 30)
            a = run("original", s, *values)
            for side in (0, 1):
                b = run(side, s, *values)
                assert a == b, (case, side, a[:2], b[:2], [hex(i) for i in range(0x1000) if a[2][i] != b[2][i]][:8])
            over += a[0]

        def weights(side, rate):
            s, out = state(rng, 1.0, 1, 0), []
            for tick in range(rate // 3):
                s = run(side, s, 1 / rate, 1, 0, rate)[2]
                if (tick + 1) % (rate // 30) == 0:
                    out.append(struct.unpack_from("<f", s, 0xa4)[0])
            return out

        console = weights("original", 30)
        assert console[3] > 0.19 and console[5] == 0
        for rate in (30, 60, 120):
            got = weights(1, rate)
            assert max(abs(a - b) for a, b in zip(got, console)) < 1e-6, (rate, got, console)
        assert weights("original", 60)[2] == 0
        print(f"melee_recover_update: {CASES} cases identical, enhanced too at 30 ticks a second ({over} at the end); "
              f"the weight at each 30th of a second: {', '.join(f'{w:.1f}' for w in console[:6])} at 30, 60 and 120, "
              f"the original's at 60: {', '.join(f'{w:.1f}' for w in weights('original', 60)[:6])}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
