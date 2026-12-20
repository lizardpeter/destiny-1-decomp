"""engine/gfx/resource_callbacks.cpp (the resource bind and re-point callbacks and their leaves) against the
original (native replay, replay.py).

The tag table (01a238a0) points at probe data: four pools of resource objects with random contents, two of them
resolving an element less its header (one element to a null object). What the leaves call is hooked to recorders
(tests/replay/resource_callbacks_probe.cpp). Each leaf case binds a random address (sometimes 0) through a
random handle (sometimes -1, sometimes a null object's); both sides must return the same, make the same calls
and leave the same memory. Then the leaves themselves are hooked, and the two dispatchers are run for every type
from 0 to 19: both sides must call the same leaf with the same arguments and return what it returned.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d2e80", "gfx_resource_bind"), ("ps4-0133", "007d3160", "gfx_resource_rebind"),
             ("ps4-0133", "007d4d40", "texture_bind"), ("ps4-0133", "007d4840", "texture_rebind"),
             ("ps4-0133", "007d4c30", "vertex_buffer_bind"), ("ps4-0133", "007d4720", "vertex_buffer_rebind"),
             ("ps4-0133", "007d4cb0", "index_buffer_bind"), ("ps4-0133", "007d47b0", "index_buffer_rebind"),
             ("ps4-0133", "007d4da0", "buffer_bind"), ("ps4-0133", "007d4b90", "pixel_shader_bind"),
             ("ps4-0133", "007d48c0", "vertex_shader_bind"), ("ps4-0133", "007d4ab0", "geometry_shader_bind"),
             ("ps4-0133", "007d4aa0", "geometry_shader_rebind"), ("ps4-0133", "007d4970", "shader_bind_11"),
             ("ps4-0133", "007d49f0", "shader_bind_12")]
CALLEES = [0x7d59f0, 0x7d61a0, 0x7d64a0, 0x162b80, 0x7d27d0, 0x0781e0, 0xf7d050]
# (va, the type its cases use)
LEAVES = [(0x7d4d40, 1), (0x7d4840, 2), (0x7d4c30, 4), (0x7d4720, 4), (0x7d4cb0, 6), (0x7d47b0, 6), (0x7d4da0, 7),
          (0x7d4b90, 8), (0x7d48c0, 9), (0x7d4ab0, 10), (0x7d4aa0, 10), (0x7d4970, 11), (0x7d49f0, 12)]
DISPATCH_HOOKS = [va for va, _ in LEAVES] + [0x001f70, 0x073d50]  # (probe hooks 7.. in this order)
CASES = 4000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("resource_callbacks_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/resource_callbacks.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_case.restype = C.c_uint32
        lib.probe_log.restype = C.c_uint32
        lib.recon_leaf.argtypes = [C.c_uint32, C.c_uint32, C.c_uint64]
        lib.recon_leaf.restype = C.c_bool
        lib.recon_dispatch.argtypes = [C.c_uint32, C.c_uint32, C.c_uint32, C.c_uint64]
        lib.recon_dispatch.restype = C.c_bool
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(CALLEES):
                hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 4096)()
            rng = random.Random(70)

            def compare(what, case, run, seed, typ):
                results = []
                for side in ("orig", "recon"):
                    h = lib.probe_case(seed, typ)
                    r = run(side, h)
                    n = lib.probe_log(log)
                    results.append((bool(r), list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((what, case, ra, rb, [hex(x) for x in la][:24], [hex(x) for x in lb][:24],
                                          [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                return results[0][0]

            for i, (va, typ) in enumerate(LEAVES):
                orig = C.CFUNCTYPE(C.c_uint8, C.c_uint32, C.c_uint64)(mem.addr + va)
                bound = 0
                for case in range(CASES):
                    seed = rng.getrandbits(64)
                    address = 0 if rng.random() < 0.1 else rng.getrandbits(48)
                    bound += compare(hex(va), case, lambda side, h: orig(h, address) & 1 if side == "orig"
                                     else lib.recon_leaf(i, h, address), seed, typ)
                print(f"{va:08x}: {CASES} cases identical ({bound} bound)", flush=True)
            for i, va in enumerate(DISPATCH_HOOKS):
                hook(mem, va, lib.probe_hook(7 + i))
            for rebind, va in ((0, 0x7d2e80), (1, 0x7d3160)):
                orig = C.CFUNCTYPE(C.c_uint8, C.c_uint32, C.c_uint32, C.c_uint64)(mem.addr + va)
                for case in range(CASES):
                    seed, typ, address = rng.getrandbits(64), rng.randrange(0, 20), rng.getrandbits(48)
                    compare(hex(va), case, lambda side, h: orig(typ, h, address) & 1 if side == "orig"
                            else lib.recon_dispatch(rebind, typ, h, address), seed, 1)
                print(f"{va:08x}: {CASES} cases identical (types 0-19)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
