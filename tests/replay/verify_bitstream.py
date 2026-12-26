"""Compare the entire stream object and storage at each buffer and shift boundary."""
import ctypes as C
import random
import struct
import sys

import replay

P, B, U32, U64 = C.c_void_p, C.c_bool, C.c_uint32, C.c_uint64
SPECS = [
    ("00072200", "bitstream_would_overflow", B, U32),
    ("00072210", "bitstream_failed", B),
    ("00072230", "bitstream_data", P, P),
    ("00072240", "bitstream_init", None, P, U32),
    ("00072290", "bitstream_begin", None, U32),
    ("00072350", "bitstream_pop", None, B),
    ("000723b0", "bitstream_begin_write", None, U32),
    ("00072400", "bitstream_begin_read", None),
    ("000724b0", "bitstream_begin_mode4", B),
    ("00072560", "bitstream_finish_write", U32, P),
    ("00072650", "bitstream_end_read", None),
    ("00072680", "bitstream_discard_window", None),
    ("00072c70", "bitstream_read_narrow", U64, U32),
    ("00073000", "bitstream_write", None, U64, U32),
    ("00073170", "bitstream_read", U64, U32),
    ("000732a0", "bitstream_position", U32),
    ("000733a0", "bitstream_spill", None, U64, U32),
    ("00073430", "bitstream_read_bit", B),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def compare(mem, lib):
    lib.container_entry.argtypes = [U64]
    lib.container_entry.restype = P
    pairs = {}
    for va, name, result, *args in SPECS:
        fn = lib.container_entry(int(va, 16))
        if not fn:
            raise AssertionError(name)
        pairs[name] = (mem.function(int(va, 16), result, P, *args), C.CFUNCTYPE(result, P, *args)(fn))
    buf = C.create_string_buffer(384)
    base = C.addressof(buf)
    output = base + 224
    rng = random.Random(0x72240)
    calls = 0

    def check(name, *args):
        nonlocal calls
        calls += 1
        initial = bytes(buf)
        original, rebuilt = pairs["bitstream_" + name]
        expected = original(base, *args)
        after = bytes(buf)
        C.memmove(buf, initial, len(initial))
        got = rebuilt(base, *args)
        if got != expected or after != bytes(buf):
            delta = [i for i, (x, y) in enumerate(zip(after, bytes(buf))) if x != y]
            raise AssertionError((trial, name, args, expected, got, delta, initial[:72].hex()))

    # Cross every window position with every legal width, plus zero. Use short
    # tails of all sizes and deliberately unaligned starts. Calls are chained.
    for trial in range(65 * 65):
        used, width = divmod(trial, 65)
        buf.raw = rng.randbytes(len(buf))
        data = base + 256 + rng.randrange(8)
        size = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 15, 16, 32])
        check("init", data, size)
        check("data", output)
        check("begin", trial % 7)
        struct.pack_into("<I", buf, 0x40, 1 + trial % 4)
        check("pop", (trial // 4) & 1)
        check("begin_mode4")
        check("begin_read")
        c = rng.getrandbits(32)
        struct.pack_into("<I", buf, 0x24, rng.choice((size * 8, size * 8 + 1, c)))
        buf[0x1c] = trial % 3
        check("would_overflow", rng.choice((width, 0xffffffff, c)))
        check("failed")
        # Model a partially consumed word and the actual tail at the end of the buffer.
        def window():
            struct.pack_into("<QIIQ", buf, 0x28, value, used, 0x12345678, data)
        value = rng.getrandbits(64)
        window()
        check("read_narrow", width)
        window()
        check("read", width)
        check("read_bit")
        check("position")
        check("discard_window")
        check("end_read")
        check("begin_write", rng.choice((1, 2, 3, 4, 8, 16)))
        window()
        check("write", rng.getrandbits(64), width)
        if used + width > 64:
            window()
            check("spill", rng.getrandbits(64), width)
        check("finish_write", output if trial & 1 else None)
    print(f"bitstream: {calls} calls matched across 65 x 65 window positions and widths")


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("index_list_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/bitstream.cpp"])
        compare(mem, lib)


if __name__ == "__main__":
    main(sys.argv[1])
