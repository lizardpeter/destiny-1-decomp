"""ui/ui_cursor.cpp against the original (native replay, replay.py).

The curve (00237710) and screen-size (008b6c60) callees are hooked to recorders; the tag table (01a238a0) and the
engine-filled vector at 01ac63d0 point at test data. Each case randomises the cursor (area, velocity, position,
stick magnitudes, state 0-4), the tuning's five curve handles (some none, masked and unmasked tag pools), the
curves and the screen size, and the arguments (dt around the 0.034 s cap, tuning present or not). Both sides must
make the same calls with the same arguments and leave the same bytes in the probe memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00a7e060", "ui_cursor_update")]
HOOKS = [0x237710, 0x8b6c60]
CASES = 20000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("ui_cursor_probe.cpp", tmp, ["evil/shared/engine/source/ui/ui_cursor.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_cursor", "probe_tuning", "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        sig = [C.c_float, C.c_void_p, C.c_void_p]
        lib.recon.argtypes = sig
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *sig)(mem.addr + 0xa7e060)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            out = (C.c_uint64 * 256)()
            rng = random.Random(11)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                dt = rng.choice((1 / 30, 1 / 144, 0.034, 0.0339, 0.05, 0.0, rng.uniform(0, 0.1)))
                tuning = lib.probe_tuning() if rng.random() < 0.85 else None
                two = rng.choice(((2.0, 2.0, 2.0, 2.0), (2.0, 2.0, 1.5, -3.0)))
                struct.pack_into("<4f", mem.view, 0x01ac63d0, *two)
                results = []
                for side in (orig, lib.recon):
                    lib.probe_case(seed)
                    side(dt, lib.probe_cursor(), tuning)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError((case, "dt", dt, "tuning", bool(tuning), "log", len(la), len(lb), k,
                                          [hex(x) for x in la[max(0, k - 4):k + 4]], [hex(x) for x in lb[max(0, k - 4):k + 4]],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"ui_cursor_update: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
