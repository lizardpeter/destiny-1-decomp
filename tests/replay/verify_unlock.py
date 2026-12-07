"""spasaha/investment/unlock.cpp against the original (native replay, replay.py).

The unlock state (0x2000 flag bytes, 0x800 counters) is random: flag bytes 0-3 (2 is set), counters small, large
and extreme. unlock_flag_set (0028cfe0) and unlock_counter_value (0028d160) run on every index of the i16 with
random upper register bits. unlock_expression_value (0028e590) runs on random programs: every opcode (the valid
ones weighted up, the rest of the i8 range too), operands that are flag and counter indices (in and out of range)
or immediates (0, +-1, extremes), stack depths around 0, 1 and 64, counts of 0, negative and with zero low 32 bits.
Both sides run under a SIGFPE catcher: INT32_MIN / -1 must trap on both (B0203). The wrappers 0028e560,
0028e530, 0028e570 (the profile through a stand-in for 002601f0) and 0028eba0 run on the same programs.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0028cfe0", "unlock_flag_set"),
             ("ps4-0133", "0028d160", "unlock_counter_value"),
             ("ps4-0133", "0028e590", "unlock_expression_value"),
             ("ps4-0133", "0028e560", "unlock_expression_holds_in"),
             ("ps4-0133", "0028e530", "unlock_expression_holds"),
             ("ps4-0133", "0028e570", "unlock_expression_value_of"),
             ("ps4-0133", "0028eba0", "unlock_expression_present")]
ORIGINAL = [0x28e590, 0x28e560, 0x28e530, 0x28e570, 0x28eba0, 0x28cfe0, 0x28d160]
PROFILE = 0x2601f0
STACK_GUARD = 0x01a1f100
CASES = 30000
EXPRESSION = 0x5000
VALID = [1, 1, 1, 0x0a, 0x0a, 0x0b, 0x0b, 0x0b, 0x0b, 2, 0x15, 3, 4, 5, 6, 7, 8, 9, 0x0c, 0x0d, 0x0e, 0x0f,
         0x10, 0x11, 0x12, 0x13, 0x13, 0x14, 0x14]
EXTREMES = [0, 1, -1, 2, -2, 0x7FFFFFFF, -0x80000000, 0x7FFFFFFE]


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def state(rng, buf):
    flags = bytes(rng.choice((0, 0, 1, 2, 2, 3)) for _ in range(0x2000))
    counters = [rng.choice(EXTREMES + [rng.randrange(-50, 50), rng.getrandbits(32) - (1 << 31)]) for _ in range(0x800)]
    buf[4:4 + 0x2000] = flags
    buf[4 + 0x2000:4 + 0x4000] = struct.pack("<2048i", *counters)
    buf[4 + 0x1fff] = 2  # the last flag and counter, and memory just past the counters, are never 0
    struct.pack_into("<ii", buf, 4 + 0x3ffc, rng.choice([1, -7, 0x7FFFFFFF]), 0x5A5A5A5A)


def program(rng):
    shape = rng.random()
    if shape < 0.05:
        ops = [rng.choice([0x0b, 0x0b, 1, 0x0a]) for _ in range(rng.choice([63, 64, 65, 70]))]  # the stack's limit
    elif shape < 0.08:  # the division that traps (B0203) and its neighbours
        return [(0x0b, rng.choice([0x80000000, 0x7FFFFFFF, 5])), (0x0b, rng.choice([0xFFFFFFFF, 0xFFFFFFFF, 0, 1])),
                (rng.choice([0x13, 0x14]), 0)]
    else:
        ops = [rng.choice(VALID) if rng.random() < 0.9 else rng.randrange(-128, 128)
               for _ in range(rng.choice([0, 1, 2, 3, 4, 5, 8, 12, rng.randrange(1, 40)]))]
    out = []
    for code in ops:
        if code == 1:
            operand = rng.choice([rng.randrange(0x2000), rng.randrange(0x1ff0, 0x2100), rng.getrandbits(32)])
        elif code == 0x0a:
            operand = rng.choice([rng.randrange(0x800), rng.randrange(0x7f0, 0x900), rng.getrandbits(32)])
        else:
            operand = rng.choice(EXTREMES + [rng.randrange(-9, 10), rng.getrandbits(32)])
        out.append((code, operand & 0xFFFFFFFF))
    return out


def write_program(buf, ops, count):
    struct.pack_into("<qq", buf, EXPRESSION, count, 0x20 - 0x8 - 0x10)  # elements at +0x20 (&offset + offset + 0x10)
    for i, (code, operand) in enumerate(ops):
        struct.pack_into("<bxxxI", buf, EXPRESSION + 0x20 + 8 * i, code, operand)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("unlock_probe.cpp", tmp, ["evil/shared/engine/source/spasaha/investment/unlock.cpp"])
        for name in ("probe_mem", "probe_profile_hook", "probe_function", "probe_run"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_int, C.c_uint32]
        lib.probe_function.argtypes = [C.c_int]
        buf = (C.c_uint8 * 0x8000).from_address(lib.probe_mem())
        with replay.map_image(eboot) as mem:
            hook(mem, PROFILE, lib.probe_profile_hook())
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))
            rng = random.Random(590)
            state(rng, buf)

            def both(kind, index=0):
                a = lib.probe_run(mem.addr + ORIGINAL[kind], kind, index)
                b = lib.probe_run(lib.probe_function(kind), kind, index)
                if a != b:
                    raise AssertionError((kind, hex(index), hex(a), hex(b)))
                return a

            for i in range(0x10000):
                for kind in (5, 6):
                    both(kind, i | rng.getrandbits(16) << 16)
            print("unlock_flag_set, unlock_counter_value: every i16 index identical", flush=True)
            traps = nonzero = 0
            for case in range(CASES):
                if case % 2000 == 0:
                    state(rng, buf)
                ops = program(rng)
                count = rng.choice([len(ops)] * 12 + [0, -1, 1 << 32, -(1 << 32)])
                write_program(buf, ops, count)
                r = both(0)
                traps += r >> 32 & 1
                nonzero += (r & 0xFFFFFFFF) != 0
                for kind in (1, 2, 3):
                    both(kind)
                both(4, 0)
                both(4, 1)
            if traps == 0:
                raise AssertionError("no case reached the trapping division")
            print(f"unlock expressions: {CASES} programs identical ({nonzero} nonzero, {traps} trapped on both)",
                  flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
