"""Check block transfers and complete descriptor state with short and overlapping buffers."""
import ctypes as C
import random
import struct
import sys

import replay

P, U32 = C.c_void_p, C.c_uint32
SPECS = [
    ("00072e30", "bitstream_write_buffer", P, U32),
    ("000730b0", "bitstream_read_buffer", P, U32),
    ("00073260", "bitstream_append", P),
    ("000732b0", "bitstream_skip", C.c_int32),
]
FUNCTIONS = [("ps4-0133", va, name) for va, name, *_ in SPECS]


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("index_list_probe.cpp", tmp, ["evil/shared/engine/source/engine/containers/bitstream.cpp"])
        lib.container_entry.argtypes, lib.container_entry.restype = [C.c_uint64], P
        pairs = []
        for va, name, *args in SPECS:
            fn = lib.container_entry(int(va, 16))
            if not fn:
                raise AssertionError(name)
            pairs.append((name, mem.function(int(va, 16), None, P, *args), C.CFUNCTYPE(None, P, *args)(fn)))
        rng = random.Random(0x72e30)
        buf = C.create_string_buffer(1024)
        base = C.addressof(buf)
        for i in range(8192):
            buf.raw = rng.randbytes(len(buf))
            n = i % 321
            start = base + 576 + rng.randrange(8)
            extent = rng.choice((0, 1, 2, 3, 5, 7, 8, 9, 15, 16, 24, 31, 32, 40, 64))
            storage = start + rng.choice((-9, -1, 0, 1, 9, 128))
            struct.pack_into("<QQI", buf, 0, start, start + extent, extent)
            struct.pack_into("<I", buf, 0x30, i % 65)
            struct.pack_into("<Q", buf, 0x38, start)
            struct.pack_into("<Q", buf, 256, storage)
            struct.pack_into("<I", buf, 256 + 0x20, n)
            initial = bytes(buf)
            cases = [(storage, n), (storage, n), (base + 256,), (-n if i % 11 == 0 else n,)]
            for (name, original, faithful), args in zip(pairs, cases, strict=True):
                C.memmove(buf, initial, len(initial))
                original(base, *args)
                after = bytes(buf)
                C.memmove(buf, initial, len(initial))
                faithful(base, *args)
                if after != bytes(buf):
                    raise AssertionError((i, name, n, extent, storage - start))
        print("stream buffers: 32,768 matching calls and full arenas")


if __name__ == "__main__":
    main(sys.argv[1])
