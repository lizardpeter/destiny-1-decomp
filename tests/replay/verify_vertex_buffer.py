"""engine/gfx/vertex_buffer.cpp (vertex_buffer_create 007d3fc0, vertex_buffer_unlock 007d6510, vertex_buffer_lock
007d64b0, vertex_buffer_memory 007e5750) against the original (native replay, replay.py).

The tag table (01a238a0) points at probe data; the tag allocator, the tag's publish and release, the GPU
memory allocator and memcpy are hooked to recorders (tests/replay/vertex_buffer_probe.cpp) that sometimes fail.
Each case picks the kind, stride and count (sometimes 0), data (sometimes none) and flags, then unlocks an
object whose flag and lock word are random, locks an object whose kind and lock word are random, and sets up the
memory of an object whose size is random (sometimes 0). Both sides must make the same calls, return the same tag and
leave the same memory.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007d3fc0", "vertex_buffer_create"), ("ps4-0133", "007d6510", "vertex_buffer_unlock"),
             ("ps4-0133", "007d64b0", "vertex_buffer_lock"), ("ps4-0133", "007e5750", "vertex_buffer_memory")]
HOOKS = [0x0cdf40, 0x0ce4b0, 0x0ce550, 0x0b4a60, 0x12aa7c0]
CASES = 5000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("vertex_buffer_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/vertex_buffer.cpp"])
        for f in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tag_cell", "probe_unlock_object", "probe_lock_object",
                  "probe_memory_object", "recon_lock"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_void_p]
        lib.probe_log.restype = C.c_uint32
        lib.recon_create.restype = C.c_uint32
        lib.recon_create.argtypes = [C.c_void_p]
        lib.recon_memory.restype = C.c_uint32
        lib.recon_memory.argtypes = [C.c_void_p]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_tag_cell())
            create = C.CFUNCTYPE(C.c_uint32, C.c_int32, C.c_int32, C.c_int32, C.c_void_p, C.c_uint32)(mem.addr + 0x7d3fc0)
            unlock = C.CFUNCTYPE(None, C.c_void_p)(mem.addr + 0x7d6510)
            lock = C.CFUNCTYPE(C.c_uint64, C.c_void_p)(mem.addr + 0x7d64b0)
            memory = C.CFUNCTYPE(C.c_bool, C.c_int32, C.c_int32, C.c_int32, C.c_void_p, C.c_void_p)(mem.addr + 0x7e5750)
            probe = (C.c_uint8 * lib.probe_mem_size()).from_address(lib.probe_mem())
            log = (C.c_uint64 * 4096)()
            args = (C.c_int64 * 6)()
            rng = random.Random(41)
            created = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed, args)
                    if side == "orig":
                        r = create(int(args[0]), int(args[1]), int(args[2]), args[3] or None, int(args[4]) & 0xFFFFFFFF)
                        unlock(lib.probe_unlock_object())
                        r = (r, lock(lib.probe_lock_object()),
                             int(memory(int(args[0]), int(args[1]), int(args[2]), args[3] or None, lib.probe_memory_object())))
                    else:
                        r = lib.recon_create(args)
                        lib.recon_unlock()
                        r = (r, lib.recon_lock(), lib.recon_memory(args))
                    n = lib.probe_log(log)
                    results.append((r, list(log[:n]), bytes(probe)))
                if results[0] != results[1]:
                    (ra, la, ma), (rb, lb, mb) = results
                    raise AssertionError((case, list(args), ra, rb, [hex(x) for x in la][:40],
                                          [hex(x) for x in lb][:40], [hex(i) for i in range(len(ma)) if ma[i] != mb[i]][:8]))
                created += results[0][0][0] != 0xFFFFFFFF
            print(f"vertex_buffer_create, vertex_buffer_unlock, vertex_buffer_lock, vertex_buffer_memory: {CASES} cases identical ({created} returned a tag)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
