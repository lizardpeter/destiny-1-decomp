"""engine/gfx/device_context.cpp (gfx_device_init, 007e40a0) against the original (native replay, replay.py).

Every callee is hooked to a recorder (tests/replay/gfx_init_probe.cpp): the allocators hand out probe memory
(some built-in shader allocations fail), video out's open sometimes fails (the error report then goes
through the engine's report hook, set for those cases), and the recorders that build render targets, formats
or shader blobs write what the originals would. Each case starts from patterned memory and a random
ordering-system state (initialised or not). Both sides must make the same calls with the same arguments,
return the same value and leave the same device, globals, allocations and image globals.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007e40a0", "gfx_device_init")]
HOOKS = [0xf7d5a0, 0xf8a990, 0x0b48f0, 0x0f2bb0, 0x0f6550, 0xf8eba0, 0xf859b0, 0x7ed1c0, 0x8180f0, 0xf81f80, 0x0b4a60,
         0xc2e290, 0xf82aa0, 0x417af0, 0x12aba90, 0x12abaa0, 0xf84780, 0x12abab0, 0x12abac0, 0x12aba60, 0x263ef0,
         0xf82690, 0xf82ad0, 0x12abad0, 0x0b0730, 0x7e4fd0, 0xf8e910, 0x0b49b0, 0x7e5220, 0x7dc7b0, 0x05c750,
         0x12aa980, 0x12aa7c0]
GUARD, REPORT = 0x01a1f100, 0x01a231f0
ORDERING = (0x026e2c00, 0xe8)  # (the ordering system's state, through its "initialised" word at +0xdc)
DEVICE_PTR = 0x026e2e88
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("gfx_init_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp"])
        for f in ("probe_hook", "probe_report", "probe_mem", "probe_mem_size", "probe_device", "probe_globals"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon_init.restype = C.c_bool
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            struct.pack_into("<Q", mem.view, REPORT, lib.probe_report())
            orig = C.CFUNCTYPE(C.c_bool, C.c_void_p, C.c_void_p)(mem.addr + 0x7e40a0)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 4096)()
            rng = random.Random(29)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                ordering = bytes(rng.getrandbits(8) for _ in range(ORDERING[1]))
                initialised = rng.choice((0, 0, 1))
                results = []
                for side in ("orig", "recon"):
                    mem[ORDERING[0]:ORDERING[0] + ORDERING[1]] = ordering
                    struct.pack_into("<I", mem.view, 0x026e2cdc, initialised)
                    struct.pack_into("<Q", mem.view, DEVICE_PTR, 0)
                    lib.probe_case(seed, mem.addr)
                    if side == "orig": r = bool(orig(lib.probe_device(), lib.probe_globals()))
                    else: r = bool(lib.recon_init())
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(probe), bytes(mem[ORDERING[0]:ORDERING[0] + ORDERING[1]]),
                                    struct.unpack_from("<Q", mem.view, DEVICE_PTR)[0] - lib.probe_mem()))
                if results[0] != results[1]:
                    (ra, la, ma, oa, da), (rb, lb, mb, ob, db) = results
                    raise AssertionError((case, "result", ra, rb, "log", [hex(x) for x in la][:60], [hex(x) for x in lb][:60],
                                          "memory", [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8],
                                          "ordering", [hex(ORDERING[0] + i) for i in range(len(oa)) if oa[i] != ob[i]][:8], da, db))
            failed_open = lib.probe_reports() // 2
            print(f"gfx_device_init: {CASES} cases identical ({failed_open} with video out failing to open)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
