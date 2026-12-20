"""engine/gfx/resource_moves.cpp (007d3560, 007d3720, 007d37b0, 007d3960) against the original (native replay,
replay.py).

The tag table (01a238a0) points at probe data; the container, pool and link functions, the size query
(0254ee98), the memory-link notice (000e00d0) and the GPU copy queue (007da960) are recorders
(tests/replay/resource_moves_probe.cpp) that change the table as they run. Each case moves between two random
tags (the first sometimes -1) or completes a move with random values; both sides must make the same calls with
the same arguments and leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d3560", "gfx_resource_move_copy"), ("ps4-0133", "007d3720", "gfx_resource_move_copied"),
             ("ps4-0133", "007d37b0", "gfx_resource_move_commit"), ("ps4-0133", "007d3960", "gfx_resource_move_committed")]
HOOKS = [0x0de720, 0x0de660, 0x0de6f0, 0x0deb60, 0x0de1d0, 0x0de760, 0x0de790, 0x0ded70, 0x0ded80, 0x0e00d0,
         0x06fb60, 0x06dbd0, 0x06f5a0, 0x0de1e0, 0x7da960]
CASES = 10000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("resource_moves_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/resource_moves.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell", "probe_case"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        lib.recon.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.c_void_p, C.c_void_p]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            struct.pack_into("<Q", mem.view, 0x0254ee98, lib.probe_hook(15))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            moves = C.CFUNCTYPE(None, C.c_uint32, C.c_uint32)
            done = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p, C.c_uint64, C.c_uint64)
            originals = [moves(mem.addr + 0x7d3560), done(mem.addr + 0x7d3720), moves(mem.addr + 0x7d37b0),
                         done(mem.addr + 0x7d3960)]
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 512)()
            rng = random.Random(73)
            for i, va in enumerate((0x7d3560, 0x7d3720, 0x7d37b0, 0x7d3960)):
                for case in range(CASES):
                    seed = rng.getrandbits(64)
                    x, y = (C.c_uint64 * 1)(rng.getrandbits(64)), (C.c_uint64 * 1)(rng.getrandbits(64))
                    results = []
                    for side in ("orig", "recon"):
                        tags = lib.probe_case(seed)
                        a, b = tags >> 32, tags & 0xFFFFFFFF
                        if i == 0 and a == 0xFFFFFFFF: a = b  # (the copy has no -1 test)
                        if side == "orig":
                            originals[i](a, b) if i in (0, 2) else originals[i](x, y, 0, 0)
                        else:
                            lib.recon(i, a, b, x, y)
                        n = lib.probe_log(log)
                        results.append((list(log[:n]), bytes(probe)))
                    if results[0] != results[1]:
                        (la, ma), (lb, mb) = results
                        raise AssertionError((hex(va), case, [hex(v) for v in la], [hex(v) for v in lb],
                                              [hex(k) for k in range(len(ma)) if ma[k] != mb[k]][:8]))
                print(f"{va:08x}: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
