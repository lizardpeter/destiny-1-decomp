"""engine/input/input_system.cpp against the original (native replay, replay.py).

The callees (the TSC and its frequency, the millisecond clock, the thread id, the three pad calls) are hooked to
recorders in the probe, and memset's import slot points at the host's. Each case fills the input globals with
random bytes, then sets what decides the paths: initialised or not, buffer index 0 or 1, a first update
(last TSC 0) or not, owner words free, held by this thread or by another, TSC deltas from 0 to several seconds
(more than 100 ms clamps), and a random sub-millisecond remainder. Both sides must make the same calls with the
same arguments, in the same order, and leave every byte of the globals the same.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000acf80", "input_update"), ("ps4-0133", "000ad160", "input_reset")]
GLOBALS, SIZE = 0x01ad40d0, 0xd30
HOOKS = [0x069780, 0x069790, 0x0697a0, 0x0f7c30, 0x0ae1e0, 0x0ae260, 0x0ae390]
MEMSET_SLOT = 0x01a20200
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"  # mov rax, target; jmp rax


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("input_system_probe.cpp", tmp, ["evil/shared/engine/source/engine/input/input_system.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_set.argtypes = [C.c_uint64, C.c_uint64, C.c_uint32, C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            sides = {"input_update": (mem.function(0x0acf80, None), lib.recon_update),
                     "input_reset": (mem.function(0x0ad160, None), lib.recon_reset)}
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, MEMSET_SLOT, lib.probe_hook(7))
            rng = random.Random(2)
            out = (C.c_uint64 * 256)()
            for name, (orig, recon) in sides.items():
                for case in range(CASES):
                    g = bytearray(rng.getrandbits(8) for _ in range(SIZE))
                    thread = rng.choice((5, 0x1234, 0xFFFFFFFF80000001))
                    g[0] = rng.choice((0, 1, 1, 1))
                    index = rng.choice((0, 1))
                    struct.pack_into("<i", g, 0x770, index)
                    freq = rng.choice((1_600_000_000, 1_593_000_000, 3_000_000_007))
                    last = 0 if rng.random() < 0.2 else rng.getrandbits(40)
                    delta = rng.choice((0, 1, rng.randrange(freq // 1000), rng.randrange(freq // 10),
                                        rng.randrange(5 * freq)))
                    buf = 0x10 + index * 0x3b0
                    struct.pack_into("<Q", g, buf + 0x380, last)
                    struct.pack_into("<QQ", g, buf + 0x398, rng.getrandbits(40), rng.randrange(freq * 1000))
                    for owner in (0x774, 0x780):
                        struct.pack_into("<I", g, owner, rng.choice((0, thread & 0xFFFFFFFF, 77)))
                    tsc = (last + delta) & 0xFFFFFFFFFFFFFFFF
                    clock = rng.getrandbits(32)
                    results = []
                    for side in (orig, recon):
                        mem[GLOBALS:GLOBALS + SIZE] = bytes(g)
                        lib.probe_set(tsc, freq, clock, thread)
                        side()
                        n = lib.probe_log(out)
                        results.append((list(out[:n]), bytes(mem[GLOBALS:GLOBALS + SIZE])))
                    if results[0] != results[1]:
                        diff = [hex(i) for i in range(SIZE) if results[0][1][i] != results[1][1][i]][:8]
                        raise AssertionError((name, case, results[0][0] == results[1][0], diff))
                print(f"{name}: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
