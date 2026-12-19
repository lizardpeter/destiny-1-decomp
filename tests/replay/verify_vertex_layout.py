"""engine/gfx/device_context.cpp (vertex_layout_create 007e5860, vertex_layout_destroy 007e58f0) against the
original (native replay, replay.py).

The container allocator (000b0550, 000b0620) and memcpy are patched to the probe's stand-ins (every call
logged, the allocation failing by the case's seed); the layout container table (01ad5000) and the engine
globals' entry index (026e2e88 +0x28e6) are set at random. Both sides must make the same calls, return the
same and leave the layout the same, byte for byte.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007e5860", "vertex_layout_create"), ("ps4-0133", "007e58f0", "vertex_layout_destroy")]
CASES = 3000
STUBS = [0x000b0550, 0x000b0620, 0x012aa7c0]  # (container allocate, container free, memcpy)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("vertex_layout_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp"])
        for f in ("probe_fn", "probe_layout", "probe_elements", "probe_strides", "probe_log", "recon_create"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64]
        lib.recon_create.argtypes = [C.c_int32]
        lib.recon_destroy.argtypes = [C.c_uint64]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            globals_block = (C.c_uint8 * 0x3000)()
            struct.pack_into("<Q", mem.view, 0x026e2e88, C.addressof(globals_block))
            create = C.CFUNCTYPE(C.c_uint64, C.c_uint64, C.c_int32, C.c_uint64)(mem.addr + 0x7e5860)
            destroy = C.CFUNCTYPE(None, C.c_uint64)(mem.addr + 0x7e58f0)
            layout = (C.c_uint8 * 0x120).from_address(lib.probe_layout())
            rng = random.Random(64)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                struct.pack_into("<H", globals_block, 0x28e6, rng.randrange(0x200))
                struct.pack_into("<Q", mem.view, 0x01ad5000, rng.getrandbits(20))
                struct.pack_into("<Q", mem.view, 0x01ad5010, rng.getrandbits(12))
                count = rng.randrange(33)
                destroying = case % 4 == 3
                target = rng.choice([0, lib.probe_layout()])
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed)
                    if destroying:
                        (destroy(target) if side == "orig" else lib.recon_destroy(target))
                        r = 0
                    else:
                        r = create(lib.probe_elements(), count, lib.probe_strides()) if side == "orig" else lib.recon_create(count)
                    results.append((r or 0, bytes(layout), lib.probe_log()))
                if results[0] != results[1]:
                    raise AssertionError((case, count, destroying, results[0][0], results[1][0], results[0][2], results[1][2]))
            print(f"vertex layouts: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
