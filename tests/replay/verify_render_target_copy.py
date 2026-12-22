"""The device layer's enhanced target binding and target copies (enhanced/.../gfx/device_context.cpp).

set_render_targets (007dfd10): a slot the engine enables is bound exactly when the fill it names has a native
image; the others are cleared, as the faithful function clears a slot whose console format is not valid. The copies
(007e0040 copy_texture, 007e0ae0 copy_depth, 007e05c0 compute_copy) each hand the native renderer one copy between
the fills their two blocks name, whatever else the blocks hold; a block that names none hands over none (~0).
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = []  # (enhanced overrides only: the faithful ones are tested in verify_device_context.py)
CASES = 5000
NONE = 0xFFFFFFFF


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("render_target_copy_probe.cpp", tmp, ["../enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp"],
                           trap_native=True)
        lib.probe_viewport.restype = C.c_uint64
        with replay.map_image(eboot) as mem:
            def hook(va, target): mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"
            hook(0x7dfac0, lib.probe_viewport())
            for va in (0x7e0240, 0x7e0430): mem[va:va + 1] = b"\xc3"
            device = (C.c_uint8 * lib.probe_device_bytes())()
            tset = (C.c_uint8 * lib.probe_set_bytes())()
            rng, out = random.Random(90), (C.c_uint64 * 256)()
            bound_slots = 0
            for case in range(CASES):
                C.memmove(tset, bytes(rng.getrandbits(8) | 1 for _ in range(len(tset))), len(tset))
                enabled = [rng.choice((0, 1, 1, 2)) for _ in range(4)]
                refs = [rng.getrandbits(20) for _ in range(4)]
                depth_on, depth_ref = rng.randrange(2), rng.getrandbits(20)
                w, h = rng.choice(((0, 5), (640, 360), (1920, 1080)))
                got = (C.c_uint32 * 9)()
                live = case % 10 != 0
                lib.targets(C.byref(device), C.byref(tset), (C.c_uint32 * 12)(*enabled, *refs, depth_on, depth_ref, w, h),
                            C.byref(device) if live else None, got)
                calls = list(out[:lib.probe_log(out)])
                if not live:
                    if calls: raise AssertionError(("no context", case, calls))
                    continue
                bind = [e == 1 and r % 3 == 1 for e, r in zip(enabled, refs)]
                depth = depth_on == 1 and depth_ref % 3 == 1
                flags = [r if b else 0 for r, b in zip(refs, bind)]
                want = ([10, 0, 0, w, h] if w and h else []) + [4, *flags, depth_ref if depth else 0]
                if calls != want or list(got) != flags + [int(b) for b in bind] + [int(depth)]:
                    raise AssertionError(("targets", case, enabled, refs, calls, want, list(got)))
                bound_slots += sum(bind)
            print(f"set_render_targets (enhanced): {CASES} cases, {bound_slots} slots bound by the fill they name", flush=True)
            for case in range(CASES):
                blocks, refs = [], []
                for _ in range(2):
                    ref = rng.getrandbits(20)
                    named = rng.randrange(5) != 0
                    blocks.append((C.c_uint32 * 13)(0xD2000000 | ref if named else ref, *(rng.getrandbits(32) for _ in range(12))))
                    refs.append(ref if named else NONE)
                r = [rng.randrange(4096) for _ in range(6)]
                which = case % 5
                lib.copy(which, C.byref(device), blocks[0], blocks[1], (C.c_int32 * 6)(*r))
                want = [[1, *refs], [1, *refs], [3, refs[0]], [2, refs[0], *r[:4], refs[1], *r[4:]], [5, 0]][which]
                calls = list(out[:lib.probe_log(out)])
                if calls != want: raise AssertionError(("copy", case, which, calls, want))
            print(f"copy_texture, copy_depth, resolve_depth, compute_copy, decompress_target (enhanced): {CASES} cases", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
