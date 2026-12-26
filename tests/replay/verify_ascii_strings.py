"""ASCII helpers against the original, with identical libc primitives on both sides."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00064db0", "ascii_is_upper"),
    ("ps4-0133", "00064dc0", "ascii_is_digit"),
    ("ps4-0133", "00064df0", "ascii_is_space"),
    ("ps4-0133", "00064e10", "ascii_is_printable"),
    ("ps4-0133", "00064e20", "ascii_to_lower"),
    ("ps4-0133", "00064e90", "ascii_compare_folded"),
    ("ps4-0133", "00064f00", "ascii_compare_folded_n"),
    ("ps4-0133", "00064f60", "ascii_find_folded"),
    ("ps4-0133", "00065030", "ascii_copy"),
    ("ps4-0133", "000650a0", "ascii_length_bounded"),
    ("ps4-0133", "000650c0", "ascii_copy_n"),
    ("ps4-0133", "00065140", "ascii_append"),
    ("ps4-0133", "000651e0", "ascii_append_n"),
    ("ps4-0133", "00065290", "ascii_length_bounded_i32"),
    ("ps4-0133", "00065530", "ascii_common_prefix"),
]


def entries(lib):
    return [
        (lib.recon_upper, C.c_bool, C.c_int32),
        (lib.recon_digit, C.c_bool, C.c_int32),
        (lib.recon_space, C.c_bool, C.c_uint8),
        (lib.recon_print, C.c_bool, C.c_int32),
        (lib.recon_lower, C.c_int32, C.c_int32),
        (lib.recon_compare, C.c_int32, C.c_void_p, C.c_void_p),
        (lib.recon_compare_n, C.c_int32, C.c_void_p, C.c_void_p, C.c_uint64),
        (lib.recon_find, C.c_void_p, C.c_void_p, C.c_void_p),
        (lib.recon_copy, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int64),
        (lib.recon_length, C.c_int64, C.c_void_p, C.c_int64),
        (lib.recon_copy_n, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int64, C.c_int64),
        (lib.recon_append, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int64),
        (lib.recon_append_n, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int64, C.c_int64),
        (lib.recon_length32, C.c_int64, C.c_void_p, C.c_int32),
        (lib.recon_prefix, C.c_uint64, C.c_void_p, C.c_void_p),
    ]


CASES = 4096


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("ascii_strings_probe.cpp", tmp, ["evil/shared/engine/source/engine/core/ascii_strings.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))

        host = C.CDLL(None)
        for va, fn in ((0x012aa810, host.strlen), (0x012aabc0, host.strncpy), (0x012aa980, host.memset)):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(fn, C.c_void_p).value) + b"\xff\xe0"

        rng = random.Random(0x64e90)
        arena = C.create_string_buffer(384)
        a, b, dest = (C.addressof(arena) + i for i in (16, 144, 272))
        for case in range(CASES):
            c = case - 256 if case < 768 else rng.choice((0x7fffffff, -0x80000000, rng.randint(-100000, 100000)))
            left = rng.randbytes(rng.randrange(81)).split(b"\0")[0]
            part = left[rng.randrange(len(left) + 1):]
            right = rng.choice((b"", left, left.swapcase(), part.swapcase(), left + b"Z", rng.randbytes(72)))
            if case % 8 == 0:
                left, right = rng.choice(((b"aaAaB", b"Aab"), (b"ABC", b"abcd"), (b"\xff", b""),
                                          (b"\x80", b"a"), (b"\xfe", b"\xff"), (b"", b"abc")))
            capacity = rng.choice((1, 2, 16, 80, rng.randrange(1, 97)))
            limit = rng.choice((-1, 0, 1, len(left), len(right), capacity - 1, capacity, capacity + 1, 0x7fffffff))
            count = rng.choice((0, 1, len(left), len(right), (1 << 64) - 1, rng.randrange(97)))
            state = bytearray(rng.randbytes(len(arena)))
            state[16:17 + len(left)] = left + b"\0"
            state[144:145 + len(right)] = right + b"\0"
            # The append contracts require a terminator inside the destination capacity.
            state[272 + rng.randrange(capacity)] = 0
            original_bytes = bytes(state)
            args = [(c,)] * 5 + [
                (a, b), (a, b, count), (a, b), (dest, b, capacity), (a, limit),
                (dest, b, capacity, limit), (dest, b, capacity), (dest, b, capacity, limit),
                (a, limit), (a, b),
            ]
            for (name, original, recon), values in zip(calls, args, strict=True):
                arena.raw = original_bytes
                expected = original(*values)
                after = arena.raw
                arena.raw = original_bytes
                actual = recon(*values)
                assert actual == expected and arena.raw == after, (name, case, values, expected, actual)
        print(f"ascii_strings: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
