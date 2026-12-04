"""engine/input/input_keyboard_mouse.cpp against the original (native replay, replay.py).

Each case fills the input globals (01ad40d0, 0xd30 bytes) and the blocked-input mouse state (01ad4ec0) with
random bytes, sets the blocked and mouse-present flags at random, and calls each function on both sides with
keys from below the table to past the modifier codes. The return value (at the prototype's width) and every byte
of both regions must be the same.
"""
import ctypes as C
import random
import sys

import replay

FUNCTIONS = [("ps4-0133", "000ad300", "input_key_down_frames"), ("ps4-0133", "000ad3a0", "input_key_held_time"),
             ("ps4-0133", "000ad670", "input_mouse_state"),
             ("ps4-0133", "000ad6a0", "input_mouse_button_down_frames"),
             ("ps4-0133", "000ad6c0", "input_mouse_button_held_time")]
GLOBALS, GLOBALS_SIZE = 0x01ad40d0, 0xd30
BLOCKED_MOUSE, BLOCKED_MOUSE_SIZE = 0x01ad4ec0, 0xc
CASES = 3000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("input_keyboard_mouse_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/input/input_keyboard_mouse.cpp"])
        with replay.map_image(eboot) as mem:
            # (name, original, reconstruction, width mask, argument range)
            calls = [
                ("input_key_down_frames", mem.function(0x0ad300, C.c_uint32, C.c_int32), lib.recon_key_down_frames,
                 0xFF, range(-4, 0x74)),
                ("input_key_held_time", mem.function(0x0ad3a0, C.c_uint32, C.c_int32), lib.recon_key_held_time,
                 0xFFFF, range(-4, 0x74)),
                ("input_mouse_state", mem.function(0x0ad670, C.c_uint64), lib.recon_mouse_state,
                 0xFFFFFFFFFFFFFFFF, None),
                ("input_mouse_button_down_frames", mem.function(0x0ad6a0, C.c_uint32, C.c_int32),
                 lib.recon_mouse_button_down_frames, 0xFF, range(-4, 12)),
                ("input_mouse_button_held_time", mem.function(0x0ad6c0, C.c_uint32, C.c_int32),
                 lib.recon_mouse_button_held_time, 0xFFFF, range(-4, 12)),
            ]
            for _, _, recon, _, _ in calls:
                recon.restype = C.c_uint64 if recon is lib.recon_mouse_state else C.c_uint32
            rng = random.Random(1)
            regions = [(GLOBALS, GLOBALS_SIZE), (BLOCKED_MOUSE, BLOCKED_MOUSE_SIZE)]
            for name, orig, recon, mask, args in calls:
                for case in range(CASES):
                    state = [bytes(rng.getrandbits(8) for _ in range(n)) for _, n in regions]
                    g = bytearray(state[0])
                    g[1] = rng.choice((0, 0, 0, 1, 0xFF))  # blocked
                    g[3] = rng.choice((0, 1, 1, 0x80))     # mouse_present
                    state[0] = bytes(g)
                    arg = () if args is None else (rng.choice(args),)
                    results = []
                    for side in (orig, recon):
                        for (va, n), b in zip(regions, state):
                            mem[va:va + n] = b
                        r = side(*arg) & mask
                        results.append((r, [bytes(mem[va:va + n]) for va, n in regions]))
                    assert results[0] == results[1], (name, case, arg, hex(results[0][0]), hex(results[1][0]))
                print(f"{name}: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
