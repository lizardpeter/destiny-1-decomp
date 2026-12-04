"""omaha/player_control/camera_impulse.cpp against the original (native replay, replay.py).

Every callee of camera_impulse_sample (00900ad0) is hooked to a recorder (fmodf through its import slot); the
impulses pointer (0273da50) and the tag table (01a238a0) point at probe data. Each case randomises the eight
impulses (free slots, both sums, looping, negative and finished times, masked tag pools), the zoom, the nominal
tick and the arguments (tick, slot 0-3, paused). Both sides must make the same calls with the same arguments
and return the same result, and the outputs and probe memory must be identical.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00900ad0", "camera_impulse_sample")]
HOOKS = [0x906f70, 0x923110, 0xbd35b0, 0xbd3740, 0x591b80, 0x239650, 0x0ab3c0, 0x0aa760]
FMODF_SLOT = 0x01a20a08
CASES = 4000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("camera_impulse_probe.cpp", tmp, ["evil/shared/engine/source/omaha/player_control/camera_impulse.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_impulses", "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        sig = [C.c_float, C.c_int32, C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon.argtypes = sig
        lib.recon.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint64, *sig)(mem.addr + 0x900ad0)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, FMODF_SLOT, lib.probe_hook(len(HOOKS)))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x0273da50, lib.probe_impulses())
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            outs = (C.c_float * 6).from_address(pm + 0x7f00)
            log = (C.c_uint64 * 4096)()
            rng = random.Random(7)
            active = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                tick = rng.choice((1 / 30, 1 / 60, 1 / 144, rng.uniform(0, 0.1), 0.0))
                slot = rng.choice((0, 0, 0, 1, 2, 3))
                results = []
                for side in (orig, lib.recon):
                    lib.probe_case(seed)
                    for i in range(6):
                        outs[i] = 7.0
                    r = side(tick, slot, pm + 0x7f00, pm + 0x7f08, pm + 0x7f10)
                    n = lib.probe_log(log)
                    results.append((r & 0xff, list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError((case, "slot", slot, "tick", tick, "result", ra, rb, "log", len(la), len(lb), k,
                                          [hex(x) for x in la[max(0, k - 4):k + 4]], [hex(x) for x in lb[max(0, k - 4):k + 4]],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6]))
                active += results[0][0] != 0
            print(f"camera_impulse_sample: {CASES} cases identical ({active} with active impulses)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
