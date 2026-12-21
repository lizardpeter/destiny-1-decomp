"""engine/gfx/device_context.cpp (device_default_resources, 007dc7b0) against the original (native replay,
replay.py).

Every callee is hooked to a recorder (tests/replay/device_defaults_probe.cpp): the texture and sampler
builders write what the case's seed decides, the allocator hands out probe memory and the fill really fills
it. Each case starts from patterned device memory and patterned image globals around the default texture
and sampler (026df280..026df300). Both sides must make the same calls with the same arguments and leave the
same device, texture memory and image globals.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007dc7b0", "device_default_resources")]
HOOKS = [0xf848f0, 0xf83530, 0x0b4a60, 0x12aa980, 0xf841b0, 0xf839a0, 0xf82bd0, 0xf82c00, 0xf82d00, 0xf82cb0,
         0xf82da0, 0xf82d20, 0xf81ee0, 0xf82d40, 0xf82c20]
GLOBALS = (0x026df280, 0x80)
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("device_defaults_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp",
                                                               "../enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp"],
                           trap_native=True)
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_device"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            orig = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7dc7b0)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 256)()
            rng = random.Random(31)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                globals_ = bytes(rng.getrandbits(8) for _ in range(GLOBALS[1]))
                results = []
                for side in ("orig", "recon"):
                    mem[GLOBALS[0]:GLOBALS[0] + GLOBALS[1]] = globals_
                    lib.probe_case(seed, mem.addr)
                    if side == "orig": orig(lib.probe_device())
                    else: lib.recon_defaults()
                    n = lib.probe_log(log)
                    results.append((list(log[:n]), bytes(probe), bytes(mem[GLOBALS[0]:GLOBALS[0] + GLOBALS[1]])))
                if results[0] != results[1]:
                    (la, ma, ga), (lb, mb, gb) = results
                    raise AssertionError((case, "log", [hex(x) for x in la][:60], [hex(x) for x in lb][:60],
                                          "memory", [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8],
                                          "globals", [hex(GLOBALS[0] + i) for i in range(len(ga)) if ga[i] != gb[i]][:8]))
            print(f"device_default_resources: {CASES} cases identical", flush=True)
            # P0078: the enhanced one describes the two textures and writes their texels natively (no T#, texture
            # memory, fill or base calls: 1, 2, 4, 5, 6, 7), user PA off, the sampler and the device as the faithful
            for case in range(CASES):
                seed = rng.getrandbits(64)
                globals_ = bytes(rng.getrandbits(8) for _ in range(GLOBALS[1]))
                mem[GLOBALS[0]:GLOBALS[0] + GLOBALS[1]] = globals_
                lib.probe_case(seed, mem.addr)
                orig(lib.probe_device())
                faithful = list(log[:lib.probe_log(log)])
                device = bytes(probe)
                mem[GLOBALS[0]:GLOBALS[0] + GLOBALS[1]] = globals_
                lib.probe_case(seed, mem.addr)
                lib.recon_defaults_enhanced()
                got = list(log[:lib.probe_log(log)])
                t1, t2 = 0x026df294, 0x026df2b4  # (as the probe logs image addresses)
                want = [30, t1, 0xD1DE0001, 0xFAC00A, 256, 256, 1, 31, t1, 0, 1024, 256, 0xFF,
                        30, t2, 0xD1DE0002, 0xFAC00A, 256, 256, 1, 31, t2, 0, 1024, 256, 0x00]
                sampler = faithful[next(k for k in range(len(faithful) - 1) if faithful[k:k + 2] == [8, 0x026df2d4]):]
                if got != want + sampler:
                    raise AssertionError(("enhanced calls", case, [hex(x) for x in got][:40], [hex(x) for x in want + sampler][:40]))
                g = bytes(mem[GLOBALS[0]:GLOBALS[0] + GLOBALS[1]])
                if g[0x12] != 0 or g[0x14:0x54] != bytes(0x40):  # (user PA off; both texture objects zeroed)
                    raise AssertionError(("enhanced globals", case))
                # (the device: as the faithful; probe memory beyond it held the texture memory the PC has none of)
                if bytes(probe)[:0x2840] != device[:0x2840]:
                    raise AssertionError(("enhanced device", case))
            print(f"device_default_resources (enhanced): {CASES} cases: native textures, the faithful sampler", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
