"""engine/gfx/gpu_watchdog.cpp (gpu_watchdog_start, 008061a0) against the original (native replay, replay.py).

Every callee is hooked to a recorder: the affinity query (000f8530), the thread's creation (000f86e0), name
(000f84f0) and start (000f8220), and the kernel event queue's creation (sceKernelCreateEqueue, 012abaa0) and
GPU exception event (sceKernelAddGpuExceptionEvent, 012abb30), whose results each case chooses (success or a
failure code), with the watchdog's state and armed flag set beforehand to random values. Both sides must make
the same calls with the same arguments, return the same value and leave the same watchdog globals.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "008061a0", "gpu_watchdog_start")]
HOOKS = [0x0f8530, 0x0f86e0, 0x0f84f0, 0x12abaa0, 0x12abb30, 0x0f8220]
GLOBALS, SIZE = 0x026ec300, 0x80  # (the thread object through the armed flag)
GUARD = 0x01a1f100  # (the stack guard's import slot)
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("gpu_watchdog_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/gpu_watchdog.cpp"])
        lib.probe_hook.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64, C.c_int32, C.c_int32]
        lib.probe_log.restype = C.c_uint32
        lib.recon_start.restype = C.c_bool
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            orig = C.CFUNCTYPE(C.c_bool)(mem.addr + 0x8061a0)
            log = (C.c_uint64 * 256)()
            rng = random.Random(23)
            outcomes = {}
            for case in range(CASES):
                body = bytes(rng.getrandbits(8) for _ in range(SIZE))
                create = rng.choice((0, 0, 0, -0x7FFDFFF0, rng.getrandbits(31) | 1))
                add = rng.choice((0, 0, -0x7FFDFFF0, rng.getrandbits(31) | 1))
                armed = rng.choice((0, 0, 1, rng.getrandbits(8)))
                seed = rng.getrandbits(64)
                results = []
                for side in (orig, lib.recon_start):
                    mem[GLOBALS:GLOBALS + SIZE] = body
                    mem[0x026ec370] = armed
                    lib.probe_case(seed, mem.addr, create, add)
                    r = bool(side())
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(mem[GLOBALS:GLOBALS + SIZE])))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, "result", ra, rb, "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "globals", [hex(GLOBALS + i) for i in range(SIZE) if ma[i] != mb[i]][:8]))
                key = (results[0][0], create == 0, add == 0)
                outcomes[key] = outcomes.get(key, 0) + 1
            print(f"gpu_watchdog_start: {CASES} cases identical ({sum(v for k, v in outcomes.items() if k[0])} started, "
                  f"{sum(v for k, v in outcomes.items() if not k[0])} not)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
