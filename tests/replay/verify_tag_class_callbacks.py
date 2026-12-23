"""engine/gfx/tag_class_callbacks.cpp (graphics_tag_classes_register, 007e7b40) against the original (replay.py).

The registration it calls (000e7b00) is a recorder. The four class ids are read through pointers (01947f48, 01947f38,
01947f28, 01947f18) that are null or point at a random id; both sides must register the same ids, masks, flags and
callbacks in the same order. The enhanced override (P0099) must make those calls and one more, for the sampler class,
whose callback hands the descriptor (data + 8) to the native renderer when a tag has loaded and does nothing else.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007e7b40", "graphics_tag_classes_register")]
CELLS = [0x01947F48, 0x01947F38, 0x01947F28, 0x01947F18]
GUARD = 0x01A1F100  # the stack-guard import's slot (0x7e7b50 + 0x12375b0)
CASES = 2000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("tag_class_callbacks_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/tag_class_callbacks.cpp",
                                                                   "../enhanced/evil/shared/engine/source/engine/gfx/tag_class_callbacks.cpp"])
        lib.probe_hook.restype = lib.probe_event.restype = C.c_uint64
        lib.probe_take.restype = C.c_uint32
        lib.probe_event.argtypes = [C.c_uint64, C.c_uint32, C.c_uint32, C.c_uint64]
        with replay.map_image(eboot) as mem:
            mem[0xE7B00:0xE7B00 + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook()) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            orig = C.CFUNCTYPE(None)(mem.addr + 0x7E7B40)
            rng = random.Random(99)
            out, ids = (C.c_uint64 * 64)(), (C.c_uint32 * 4)()

            def run(f):
                f()
                n = lib.probe_take(out)
                return [tuple(out[i * 4:i * 4 + 4]) for i in range(n)]

            for case in range(CASES):
                for i, cell in enumerate(CELLS):
                    ids[i] = rng.getrandbits(32)
                    struct.pack_into("<Q", mem.view, cell, 0 if rng.random() < 0.25 else C.addressof(ids) + i * 4)
                want, got, enhanced = run(orig), run(lib.recon), run(lib.recon_enhanced)
                if len(want) != 4 or want != got or enhanced[:4] != want or len(enhanced) != 5:
                    raise AssertionError((case, want, got, enhanced))
            sampler = enhanced[4]
            if sampler[:3] != (0x80801A42, 1, 0):
                raise AssertionError(sampler)
            for event in range(12):
                if lib.probe_event(sampler[3], event, 0x80AF2177, 0x1000) != (0x1008 if event == 0 else 0):
                    raise AssertionError(("sampler event", event))
            print(f"graphics_tag_classes_register: {CASES} cases identical, the enhanced one too, with the sampler class", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
