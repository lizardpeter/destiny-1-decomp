"""engine/input/input_abstraction.cpp against the original (native replay, replay.py).

Every callee of input_abstraction_update (00926910) is hooked to a recorder in the probe, including the
keyboard and mouse readers and the atan2f and _FSin import slots; the stack-guard slot and the two binding-kind
pointers (019b3300, 019b3308) point at probe values. A case fills the settings, the four players' state and the
flags with random bytes, and the probe builds pads (some idle), per-player stick settings (all four modes,
dead zones from below 0 to above 1) and remap tables with touch-region, swipe and other records. Both sides must
make the same calls with the same arguments in the same order and leave the same bytes.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00926910", "input_abstraction_update")]
REGION, SIZE = 0x0273ed40, 0xec0
HOOKS = [0x001f70, 0x926600, 0x0ad120, 0x0ad140, 0x0ad490, 0x5287f0, 0x0ab190, 0x92e580, 0x0915e0, 0x5288b0,
         0x528780, 0x528a00, 0x926320, 0x0014d0, 0x05ce00, 0x0ad300, 0x0ad3a0, 0x0ad670, 0x0ad6a0, 0x0ad6c0]
SLOTS = [0x01a20500, 0x01a20258, 0x01a1f100, 0x019b3300, 0x019b3308]  # atan2f, _FSin, stack guard, kinds
CASES = 4000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("input_abstraction_probe.cpp", tmp, ["evil/shared/engine/source/engine/input/input_abstraction.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            orig = mem.function(0x926910, None)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            for i, slot in enumerate(SLOTS):
                struct.pack_into("<Q", mem.view, slot, lib.probe_hook(len(HOOKS) + i))
            rng = random.Random(3)
            out = (C.c_uint64 * 8192)()
            for case in range(CASES):
                g = bytearray(rng.getrandbits(8) for _ in range(SIZE))
                if rng.random() < 0.5:  # tame values: zeros with small floats, so idle and inactive paths run too
                    g = bytearray(SIZE)
                    for _ in range(rng.randrange(40)):
                        g[rng.randrange(SIZE)] = rng.getrandbits(8)
                for off in (0x98, 0x98 + 0xa8, 0x98 + 0x150, 0x98 + 0x1f8):  # stick layouts 0-4
                    struct.pack_into("<h", g, off, rng.randrange(5))
                g[0xea9] = rng.choice((0, 1))
                seed = rng.getrandbits(64)
                results = []
                for side in (orig, lib.recon_update):
                    mem[REGION:REGION + SIZE] = bytes(g)
                    lib.probe_case(seed)
                    side()
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(mem[REGION:REGION + SIZE])))
                if results[0] != results[1]:
                    a, b = results
                    first = next((i for i in range(min(len(a[0]), len(b[0]))) if a[0][i] != b[0][i]), None)
                    diff = [hex(REGION + i) for i in range(SIZE) if a[1][i] != b[1][i]][:8]
                    raise AssertionError((case, "log", len(a[0]), len(b[0]), first,
                                          a[0][max(0, (first or 0) - 4):(first or 0) + 6],
                                          b[0][max(0, (first or 0) - 4):(first or 0) + 6], "mem", diff))
            print(f"input_abstraction_update: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
