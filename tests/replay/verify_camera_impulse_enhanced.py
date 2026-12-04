"""The enhanced camera_impulse_sample (P0003, enhanced/.../camera_impulse.cpp) against the original (native
replay, replay.py), with the faithful test's recorders and cases.

The original is run with the console's nominal tick (1/30 s), where its tick factor is tick x 30 as the
enhanced one's is at every rate. Both must make the same calls with the same arguments (the enhanced one no
longer asks for the nominal tick, 00591b80), return the same result, leave the same probe memory, and give the
same kick to float rounding (the original divides by 1/30, the enhanced one multiplies by 30). Then the property
itself: over one second of ticks at 30, 60, 144 and 240 Hz, the summed kick of a fixed set of one-second
impulses is the same to within the curve's sampling (10%).
"""
import ctypes as C
import math
import random
import struct
import sys

import replay
import verify_camera_impulse as faithful

FUNCTIONS = []  # P0003: tested here, recorded in records/patches.tsv
CASES = 4000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("camera_impulse_enhanced_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/player_control/camera_impulse.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/player_control/camera_impulse.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_impulses", "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        sig = [C.c_float, C.c_int32, C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon_enhanced.argtypes = sig
        lib.recon_enhanced.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint64, *sig)(mem.addr + 0x900ad0)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, faithful.FMODF_SLOT, lib.probe_hook(len(faithful.HOOKS)))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x0273da50, lib.probe_impulses())
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            outs = (C.c_float * 6).from_address(pm + 0x7f00)
            log = (C.c_uint64 * 4096)()
            rng = random.Random(8)
            lib.probe_nominal30(1)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                tick = rng.choice((1 / 30, 1 / 60, 1 / 144, 1 / 240, rng.uniform(0, 0.1), 0.0))
                slot = rng.choice((0, 0, 0, 1, 2, 3))
                results = []
                for side in (orig, lib.recon_enhanced):
                    lib.probe_case(seed)
                    for i in range(6):
                        outs[i] = 7.0
                    r = side(tick, slot, pm + 0x7f00, pm + 0x7f08, pm + 0x7f10)
                    n = lib.probe_log(log)
                    calls = list(log[:n])
                    results.append((r & 0xff, calls, bytes(probe[:0x7f00]), list(outs)))
                (ra, la, ma, oa), (rb, lb, mb, ob) = results
                where = (case, "slot", slot, "tick", tick)
                if len(la) == len(lb) + 1:
                    k = next((i for i in range(len(lb)) if la[i] != lb[i]), len(lb))
                    assert la[k] == 5, where + ("the only extra call must be the nominal tick", k)
                    la = la[:k] + la[k + 1:]
                assert ra == rb, where + ("result",)
                # the curve calls' arguments don't depend on the factor; the output sums do (checked below)
                assert la[:len(la) - 12] == lb[:len(lb) - 12] and len(la) == len(lb), where + ("calls",)
                assert ma == mb, where + ("memory",)
                for i in range(6):
                    assert math.isclose(oa[i], ob[i], rel_tol=1e-5, abs_tol=1e-6), where + ("output", i, oa[i], ob[i])
            # the property: one second of a fixed kick at different tick rates
            lib.probe_nominal30(0)
            totals = {}
            for rate in (30, 60, 144, 240):
                seed = 12345
                imp = (C.c_float * 0xb0).from_address(lib.probe_impulses())
                acc = [0.0, 0.0]
                for k in range(rate):
                    lib.probe_case(seed)
                    lib.probe_long_impulses()
                    for i in range(8):  # the same impulses each tick, advancing in time
                        imp[0x2a0 // 4 + i] = k / rate
                    lib.recon_enhanced(1 / rate, 0, pm + 0x7f00, pm + 0x7f08, pm + 0x7f10)
                    acc[0] += outs[0]
                    acc[1] += outs[1]
                totals[rate] = acc
            base = totals[30]
            for rate, t in totals.items():
                for i in range(2):
                    assert abs(t[i] - base[i]) <= 0.1 * max(abs(base[i]), 1e-3), ("rate", rate, t, base)
            print(f"enhanced camera_impulse_sample: {CASES} cases as the original at the console's tick; one second "
                  f"of kick at 30/60/144/240 Hz: " + ", ".join(f"{r}: {t[0]:.4f} {t[1]:.4f}" for r, t in totals.items()),
                  flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
