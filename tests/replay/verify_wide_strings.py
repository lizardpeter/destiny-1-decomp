"""Exhaustive single-unit case conversion and randomized 16-bit string replay.

The engine folds one unit at a time through the original function addresses. For the four
callers, save the original outputs before replacing both case functions with the reconstructed
ones, so the second pass also detects mismatches when the complete group is installed.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00065800", "wide_compare"),
    ("ps4-0133", "00065850", "wide_length"),
    ("ps4-0133", "00065880", "wide_length_bounded"),
    ("ps4-0133", "000658b0", "wide_length_bounded_i32"),
    ("ps4-0133", "00065910", "wide_append"),
    ("ps4-0133", "00065980", "wide_compare_through"),
    ("ps4-0133", "000659d0", "wide_copy_units"),
    ("ps4-0133", "00065a00", "wide_copy"),
    ("ps4-0133", "00065a70", "wide_find"),
    ("ps4-0133", "00065b20", "wide_lower_through"),
    ("ps4-0133", "00065b80", "wide_lower"),
    ("ps4-0133", "00065c60", "wide_upper_through"),
    ("ps4-0133", "00065cc0", "wide_upper"),
    ("ps4-0133", "00065da0", "wide_compare_folded"),
    ("ps4-0133", "00065e30", "wide_compare_folded_through"),
]


def entries(lib):
    return [
        (lib.recon_compare, C.c_int32, C.c_void_p, C.c_void_p),
        (lib.recon_length, C.c_uint64, C.c_void_p),
        (lib.recon_bounded, C.c_uint64, C.c_void_p, C.c_uint64),
        (lib.recon_bounded32, C.c_uint64, C.c_void_p, C.c_int32),
        (lib.recon_append, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_through, C.c_int32, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_copy_units, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_copy, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_find, C.c_void_p, C.c_void_p, C.c_void_p),
        (lib.recon_lower_text, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_lower, C.c_uint16, C.c_uint16),
        (lib.recon_upper_text, C.c_void_p, C.c_void_p, C.c_int32),
        (lib.recon_upper, C.c_uint16, C.c_uint16),
        (lib.recon_folded, C.c_int32, C.c_void_p, C.c_void_p),
        (lib.recon_folded_through, C.c_int32, C.c_void_p, C.c_void_p, C.c_int32),
    ]


CASES = 2048


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("wide_strings_probe.cpp", tmp, ["evil/shared/engine/source/engine/core/wide_strings.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))

        def install(va, fn):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(fn, C.c_void_p).value) + b"\xff\xe0"

        install(0x012aa820, C.CDLL(None).memcmp)
        for name, original, recon in (calls[10], calls[12]):
            for code in range(65536):
                assert original(code) == recon(code), (name, hex(code))

        rng = random.Random(0x65b80)
        arena = C.create_string_buffer(768)
        a, b, dest = (C.addressof(arena) + i for i in (16, 320, 544))
        pairs = [(0x41, 0x61), (0xc0, 0xe0), (0xd7, 0xf7), (0x139, 0x13a), (0x178, 0xff),
                 (0x18f, 0x259), (0x391, 0x3b1), (0xe051, 0xdf), (0xd800, 0xdc00), (0x7fff, 0xffff)]
        replay_later = []
        for case in range(CASES):
            seq = [rng.choice(pairs) for _ in range(rng.randrange(51))]
            left = [x for x, _ in seq]
            other = [y for _, y in seq]
            right = rng.choice((left, other, [], left + [0x39], left[rng.randrange(len(left) + 1):],
                                [rng.randrange(1, 65536) for _ in range(50)]))
            cap = rng.choice((1, 2, 16, 65, rng.randrange(1, 81)))
            limit = rng.choice((-1, -2147483648, 0, 1, len(left), cap - 1, 2147483647))
            count = rng.choice((0, 1, len(left), len(right), (1 << 64) - 1, rng.randrange(80)))
            state = bytearray(rng.randbytes(len(arena)))
            for offset, text in ((16, left), (320, right)):
                struct.pack_into(f"<{len(text) + 1}H", state, offset, *text, 0)
            struct.pack_into("<H", state, 544 + rng.randrange(cap) * 2, 0)
            initial = bytes(state)
            inputs = [(a, b), (a,), (a, count), (a, limit), (dest, a, cap), (a, b, limit),
                      (dest, a, rng.choice((-1, 0, 1, cap))), (dest, a, cap), (a, b), (a, limit),
                      None, (b, limit), None, (a, b), (a, b, limit)]
            for i, ((name, original, recon), args) in enumerate(zip(calls, inputs, strict=True)):
                if args is None:
                    continue
                arena.raw = initial
                expected = original(*args), arena.raw
                arena.raw = initial
                assert (recon(*args), arena.raw) == expected, (name, case, args)
                if i in (9, 11, 13, 14):
                    replay_later.append((name, recon, args, initial, expected))

        install(0x65b80, lib.recon_lower)
        install(0x65cc0, lib.recon_upper)
        for name, recon, args, initial, expected in replay_later:
            arena.raw = initial
            assert (recon(*args), arena.raw) == expected, (name, "with reconstructed case functions", args)
        print(f"wide_strings: 2 x 65536 units, 13 x {CASES} string cases and {len(replay_later)}"
              " with both case functions installed, identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
