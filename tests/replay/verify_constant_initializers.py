"""Prove identity to 000790d0 after relocation and execute every registered copy."""
import ctypes as C
from pathlib import Path
import random
import re
import struct
import sys

import replay

SOURCE = "evil/shared/engine/source/engine/math/constant_initializers.cpp"
CODE = (Path(__file__).resolve().parents[2] / "src" / SOURCE).read_text()
ENTRIES = re.findall(r"^D1_FAITHFUL\(([0-9a-f]{8}), initialize_math_constants\);$", CODE, re.M)
FUNCTIONS = [("ps4-0133", va, "initialize_math_constants") for va in ENTRIES]
REFERENCE = 0x790D0
START = 0x295A870
STATE = slice(START - 16, START + 0xA0 + 16)


def normalized(mem, va):
    # Each 32-byte group contains two RIP-relative LEAs to the guard and the float.
    data = bytearray(mem[va:va + 321])
    for group in range(0, 320, 32):
        for off in (group + 3, group + 15):
            displacement, = struct.unpack_from("<i", data, off)
            struct.pack_into("<i", data, off, displacement + va - REFERENCE)
    return data


def main(eboot):
    if len(ENTRIES) != 1473 or len(set(ENTRIES)) != len(ENTRIES):
        raise AssertionError("missing or duplicate constructor")
    rng = random.Random(0x790d0)
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("math_entry_probe.cpp", tmp, [SOURCE])
        lib.math_entry.argtypes, lib.math_entry.restype = [C.c_uint64], C.c_void_p
        prototype = C.CFUNCTYPE(None)
        reference = normalized(mem, REFERENCE)
        calls = 0
        for text in ENTRIES:
            va = int(text, 16)
            entry = lib.math_entry(va)
            if not entry or normalized(mem, va) != reference:
                raise AssertionError(("entry or instruction mismatch", text))
            original, rebuilt = mem.function(va, None), prototype(entry)
            # Exhaust all guard combinations on the reference. At every other VA
            # exercise both uniform cases, individual guards and mixed states.
            masks = range(1024) if va == REFERENCE else (
                0, 1023, *(1 << i for i in range(10)), *(rng.randrange(1024) for _ in range(4)))
            for mask in masks:
                initial = bytearray(rng.randbytes(192))
                for i in range(10):
                    initial[24 + i * 16] = rng.randint(1, 255) if mask & (1 << i) else 0
                mem[STATE] = initial
                original()
                expected = bytes(mem[STATE])
                mem[STATE] = initial
                rebuilt()
                if mem[STATE] != expected:
                    raise AssertionError((text, mask))
                calls += 1
    print(f"math constants: {len(ENTRIES)} identical constructors, {calls} full-state comparisons")


if __name__ == "__main__":
    main(sys.argv[1])
