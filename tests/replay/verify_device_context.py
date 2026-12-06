"""engine/gfx/device_context.cpp (cmdlist_begin, 007dcce0) against the original (native replay, replay.py).

The record lock (0006ac60), the ordering system's two registrations (007ef890, 007ef9c0) and the cached-state
reset (007dc270) are hooked to recorders. Each case fills the device and its globals with random bytes, then
picks the next record (0-31) and the context index (0 or 1). Both sides must make the same calls with the same
arguments, return the same record and leave the same bytes in the probe memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007dcce0", "cmdlist_begin")]
HOOKS = [0x06ac60, 0x7ef890, 0x7dc270, 0x7ef9c0, 0x12aa980]  # (the last: the memset import thunk)
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("device_context_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_device", "recon"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon.argtypes = [C.c_void_p]
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(C.c_uint64, C.c_void_p)(mem.addr + 0x7dcce0)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            out = (C.c_uint64 * 64)()
            rng = random.Random(23)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in (orig, lib.recon):
                    lib.probe_case(seed)
                    ret = side(lib.probe_device())
                    n = lib.probe_log(out)
                    results.append((ret, list(out[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, "return", hex(ra), hex(rb), "log", [hex(x) for x in la], [hex(x) for x in lb],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:8]))
            print(f"cmdlist_begin: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
