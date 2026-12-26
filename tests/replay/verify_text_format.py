"""Replay integer grouping, wide format bounds and aliased narrow output."""
import ctypes as C
import random
import struct
import sys

from memory_calls import P, U64, run

I = C.c_int32
SPECS = [
    ("000660e0", "wide_format_list", I, P, I, P, P),
    ("000795e0", "format_grouped_integer", P, P, U64, C.c_int64),
    ("000796f0", "wide_to_ascii_buffer", P, P, P, I),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(t):
    rng = random.Random(0x795e0)
    buf = C.create_string_buffer(512)
    root = C.addressof(buf)
    t.watch(root, len(buf))

    def format_list(out, limit, fmt, args):
        # A stand-in observes the forwarded size, including the zero-capacity
        # underflow. Prefix space in the arena covers the original's last store.
        if 0 < limit <= 64:
            C.memset(out, 0x73, limit * 2)
        return result

    t.stub(0x12aabe0, I, [P, U64, P, P], format_list)
    values = [-(1 << 63), (1 << 63) - 1, 0]
    values += [sign * (10 ** k + delta) for k in range(19) for delta in (-1, 0, 1) for sign in (-1, 1)]
    for trial in range(4096):
        buf.raw = rng.randbytes(len(buf))
        n = values[trial] if trial < len(values) else rng.randrange(-(1 << 63), 1 << 63)
        # The size-like second argument is ignored by this routine.
        out = root + 32
        t.check("format_grouped_integer", out, rng.randrange(40), n)
        result = rng.randint(-2, 100)
        t.check("wide_format_list", out, trial % 65, root + 336, root + 392)
        src = root + 192
        for i in range(64):
            struct.pack_into("<H", buf, 192 + 2 * i, rng.choice((0, 65, 127, 128, 0xffff)))
        t.check("wide_to_ascii_buffer", src, src + rng.choice((-64, 0, 1, 2, 8, 176)), trial % 66 - 1)


def main(eboot):
    run(eboot, "../core/text_format.cpp", SPECS, compare)


if __name__ == "__main__":
    main(sys.argv[1])
