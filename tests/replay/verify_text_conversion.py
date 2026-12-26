"""Every 16-bit input unit; byte patterns including invalid sequences and truncated output."""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "000661f0", "wide_to_ascii"),
    ("ps4-0133", "00066250", "wide_to_utf8"),
    ("ps4-0133", "000663a0", "utf8_to_wide"),
    ("ps4-0133", "00066650", "ascii_to_wide"),
]


def entries(lib):
    return [
        (lib.recon_narrow, None, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p),
        (lib.recon_encode, None, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p),
        (lib.recon_decode, None, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p),
        (lib.recon_widen, None, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p),
    ]


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("text_conversion_probe.cpp", tmp, ["evil/shared/engine/source/engine/core/text_conversion.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        # Include guards, the whole destination, source and count word in each comparison.
        arena = C.create_string_buffer(512)
        src, dst, count = (C.addressof(arena) + i for i in (16, 224, 488))

        def check(i, data, capacity, want_count):
            name, original, recon = calls[i]
            args = src, dst, capacity, count if want_count else None
            initial = b"\xab" * 16 + data + b"\0\0" + b"\xcd" * (len(arena) - 18 - len(data))
            arena.raw = initial
            original(*args)
            expected = arena.raw
            arena.raw = initial
            recon(*args)
            assert arena.raw == expected, (name, data.hex(), capacity, want_count)

        for unit in range(65536):
            data = struct.pack("<H", unit)
            check(0, data, 2, True)
            check(1, data, 4, True)
            # Also cover every possible two-byte prefix, with zero termination.
            check(2, data, 3, True)
            check(3, data, 3, True)

        rng = random.Random(0x66250)
        bound = (0, 1, 0x7f, 0x80, 0x7ff, 0x800, 0xd7ff, 0xd800, 0xdc00, 0xe000, 0xffff)
        patterns = (b"", b"A", b"\x80", b"\xc0\x80", b"\xc2\xa2", b"\xe2\x82\xac",
                    b"\xed\xa0\x80", b"\xf0\x9f\x98\x80", b"\xe0\x80\x80Z",
                    b"\xf7\xbf\xbf\xbf", b"\xf8\xff", b"\xe2\x82Z", b"\xe2\x82")
        for case in range(4096):
            length = rng.randrange(48)
            units = [rng.choice(bound) if case & 1 else rng.randrange(65536) for _ in range(length)]
            wide = struct.pack(f"<{length}H", *units)
            narrow = rng.randbytes(length) if case & 1 else b"".join(rng.choices(patterns, k=8))
            cap = rng.choice((-1, 0, 1, 2, 3, 4, length, length + 1, rng.randrange(120)))
            want_count = rng.choice((True, False))
            for i in range(4):
                check(i, wide if i < 2 else narrow, cap, want_count)
        print("text_conversion: 65,536 single units or byte pairs and 4,096 strings per function identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
