"""engine/gfx/texture_builder.cpp (texture_build, 007d4e20) against the original (native replay, replay.py).

The tag table (01a238a0) points at probe data (texture objects and their low-mip memory); the build's begin
and end, the low-mip handle (sometimes none), the format query, the mip placement, the tiling set-up and the
tiler are hooked to recorders (tests/replay/texture_builder_probe.cpp; the tiler records a hash of what it
would tile). Each case picks 0-4 parts (sources absent, matching or not in size, block size, format or mips;
formats 0-3; positions and pitches) and the first mip (0-5). Both sides must make the same calls and leave the
same memory (the staging copy included).
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d4e20", "texture_build")]
HOOKS = [0x0e3d30, 0x0e3d50, 0x0de470, 0xf846b0, 0x7d6220, 0x7d61e0, 0xf8a330]
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("texture_builder_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/texture_builder.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell", "probe_staging", "probe_parts"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_void_p]
        lib.probe_log.restype = C.c_uint32
        lib.recon_build.argtypes = [C.c_void_p]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            orig = C.CFUNCTYPE(None, C.c_int32, C.c_void_p, C.c_uint32, C.c_void_p, C.c_int32, C.c_int32)(mem.addr + 0x7d4e20)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 8192)()
            args = (C.c_int64 * 4)()
            rng = random.Random(47)
            tiles = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed, args)
                    if side == "orig":
                        orig(int(args[0]) & 0xFFFFFFFF if args[0] < 2**31 else int(args[0]) - 2**32, lib.probe_staging(),
                             int(args[1]), lib.probe_parts(), int(args[2]), int(args[3]))
                    else:
                        lib.recon_build(args)
                    n = lib.probe_log(log)
                    results.append((list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (la, ma), (lb, mb) = results
                    raise AssertionError((case, list(args), [hex(x) for x in la][:60], [hex(x) for x in lb][:60],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                tiles += results[0][0][::1].count(7)
            print(f"texture_build: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
