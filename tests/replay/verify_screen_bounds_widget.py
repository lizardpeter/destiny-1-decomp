"""ui/screen_bounds_widget.cpp and its enhanced override (P0250) against the original (native replay, replay.py).

The four callees are hooked to recorders. Each case randomises the widget's bytes, its player (0-5), whether its bounds were
loaded before (also by the base update), whether the player has preferences and which of the two pairs the screen's setting
picks. Both sides must make the same calls with the same arguments and leave the same bytes.

The enhanced update with no key held does the same. With keys held, only the directions the widget has change, the right way,
by at most the speed for a tenth of a second, and stay between 0.85 and 1; a widget that is not loaded yet, or of no player,
does not change by them.
"""
import ctypes as C
import random
import struct
import sys
import time

import replay

FUNCTIONS = [("ps4-0133", "00ab05c0", "screen_bounds_widget_update")]
HOOKS = [0x999750, 0x9496E0, 0x97FBF0, 0x98AE60]
SIZE, CASES, KEYS = 0x180, 20000, 400


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("screen_bounds_widget_probe.cpp", tmp,
                           ["evil/shared/engine/source/ui/screen_bounds_widget.cpp",
                            "../enhanced/evil/shared/engine/source/ui/screen_bounds_widget.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_log.restype = C.c_uint32
        lib.probe_case.argtypes = [C.c_int, C.c_int, C.c_uint64, C.c_void_p]
        lib.probe_keys.argtypes = [C.c_float, C.c_float]
        lib.recon.argtypes = lib.recon_enhanced.argtypes = [C.c_void_p]
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0xAB05C0)
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            first = struct.unpack_from("<Q", mem.view, 0x15DFDC0)[0]
            rng = random.Random(5)
            widget, out = (C.c_uint8 * SIZE)(), (C.c_uint64 * 64)()

            def case(player=None, loaded=None):
                w = bytearray(rng.randbytes(SIZE))
                struct.pack_into("<I4f", w, 0x130, rng.randrange(6) if player is None else player, rng.uniform(.001, .01),
                                 rng.uniform(.85, 1), rng.uniform(.85, 1), 0)
                w[0x140] = rng.randrange(2) if loaded is None else loaded
                stored = (C.c_float * 4)(*(rng.uniform(.85, 1) for _ in range(4)))
                args = (rng.randrange(2), rng.random() < .1, rng.choice((first, first ^ 1, 0)), stored)
                return bytes(w), args

            def run(side, w, args):
                C.memmove(widget, w, SIZE)
                lib.probe_case(*args)
                side(C.addressof(widget))
                return list(out[:lib.probe_log(out)]), bytes(widget)

            for i in range(CASES):
                c = case()
                want = run(orig, *c)
                for name, side in (("faithful", lib.recon), ("enhanced", lib.recon_enhanced)):
                    got = run(side, *c)
                    assert got == want, (i, name, want[0], got[0])
            print(f"screen_bounds_widget_update: {CASES} cases identical, the enhanced one too with no key held")

            changed = 0
            for i in range(KEYS):
                right, up = rng.choice((-1, 0, 1)), rng.choice((-1, 0, 1))
                w, args = case(rng.randrange(6), rng.randrange(2))
                lib.probe_keys(0, 0)
                run(lib.recon_enhanced, w, args)
                time.sleep(.002)
                plain = run(lib.recon, w, args)[1]
                lib.probe_keys(right, up)
                got = run(lib.recon_enhanced, w, args)[1]
                player, speed = struct.unpack_from("<If", w, 0x130)
                live = player <= 3 and w[0x140]
                for k, (bit, way) in enumerate(((1, right), (2, up))):
                    before, after = (struct.unpack_from("<f", b, 0x138 + 4 * k)[0] for b in (plain, got))
                    if not live or not way or not w[0xAA] & bit:
                        assert before == after, (i, k, before, after)
                        continue
                    assert .8499 < after <= 1 and 0 <= (after - before) * way <= speed * 3.001, (i, k, before, after, speed)
                    changed += after != before
                assert got[:0x138] == plain[:0x138] and got[0x140:] == plain[0x140:]
            assert changed > KEYS // 8, changed  # (two of three have a key, four of six players, half are loaded, half of the directions)
            print(f"with keys held: {KEYS} cases, {changed} bounds moved the way of the keys")


if __name__ == "__main__":
    main(sys.argv[1])
