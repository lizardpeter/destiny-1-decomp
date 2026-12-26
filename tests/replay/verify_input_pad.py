"""Replay input_pad.cpp on both input buffers, all four slots and every connection mask.

Compare the return value and all bytes from InputGlobals through the gamepad module.
The blocked pad has independent contents so using a literal zero instead is observable.
"""
import ctypes as C
import itertools
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000ad2f0", "input_set_vibration_suppressed"),
    ("ps4-0133", "000ad470", "input_pad_connected"),
    ("ps4-0133", "000ad490", "gamepad_state_get"),
    ("ps4-0133", "000ad5a0", "input_pad_set_vibration"),
    ("ps4-0133", "000ad610", "input_pad_set_light_bar"),
    ("ps4-0133", "000ad6f0", "input_any_pad_button_down"),
    ("ps4-0133", "000ad9f0", "gamepad_user"),
    ("ps4-0133", "000ae550", "gamepad_remote_play"),
]

START = 0x01ad40d0
END = 0x01ad4ed8 + 0x68
BLOCKED = 0x01ad4e00 - START
MODULE = 0x01ad4ed8 - START


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("input_pad_probe.cpp", tmp, ["evil/shared/engine/source/engine/input/input_pad.cpp"])
        signatures = [
            (lib.recon_suppress, None, C.c_uint8),
            (lib.recon_connected, C.c_uint8, C.c_int32),
            (lib.recon_state, C.c_void_p, C.c_int32),
            (lib.recon_vibration, None, C.c_int32, *([C.c_float] * 4)),
            (lib.recon_light, None, C.c_int32, C.c_void_p),
            (lib.recon_down, C.c_bool, C.c_uint32),
            (lib.recon_user, C.c_int32),
            (lib.recon_remote_play, C.c_bool, C.c_int32),
        ]
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, signatures, strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))

        rng = random.Random(0xad470)
        edge = (-0.0, 1.0, float("inf"), float("nan"))
        cases = itertools.product(range(2), range(16), (0, 255), range(17), range(4))
        for count, (index, mask, blocked, button, slot) in enumerate(cases, 1):
            state = bytearray(rng.randbytes(END - START))
            state[1] = blocked
            struct.pack_into("<i", state, 0x770, index)
            base = 0x10 + 0x3b0 * index
            for i in range(4):
                state[base + i] = rng.choice((1, 2, 255)) if mask & (1 << i) else 0
                # One live counter, including cases where only a disconnected slot has it.
                state[base + 0x10 + 0xc0 * i + 4 + button] = 255 if i == slot else 0
                record = MODULE + 4 + i * 0x18
                state[record + 0x10] = (button >> 1) & 1
                state[record + 0x15] = button & 1
            state[BLOCKED + 4 + button] = rng.choice((0, 1, 128))
            vibration = edge if button == 0 else struct.unpack("<4f", rng.randbytes(16))
            # Independent source, self-copy and both overlap directions.
            dest = base + 0x350 + 12 * slot
            rgb = mem.addr + START + (0x800, dest, dest + 4, dest - 4)[button % 4]
            inputs = [(rng.randrange(256),), (slot,), (slot,), (slot, *vibration), (slot, rgb),
                      (button,), (), (slot,)]
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                mem[START:END] = state
                expected = original(*args)
                after = bytes(mem[START:END])
                mem[START:END] = state
                actual = recon(*args)
                assert expected == actual and after == bytes(mem[START:END]), (
                    name, count, index, mask, blocked, button, slot, expected, actual)
        print(f"input_pad: {len(calls)} functions, {count} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
