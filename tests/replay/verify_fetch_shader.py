"""engine/gfx/fetch_shader.cpp (the vertex fetch shader generator: fetch_shader_plan 00f82fe0, fetch_shader_write
00f83180, fetch_shader_size 00f8e960, fetch_shader_generate 00f8e9d0) against the original (native replay).

Random vertex shader headers (register words, input counts, usage slots with and without the vertex buffer table,
input tables, vertex and instance offset registers), with and without step tables, and random build records with
remap tables for the writer: both sides must write the same program, sizes and fields.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f82fe0", "fetch_shader_plan"), ("ps4-0133", "00f83180", "fetch_shader_write"),
             ("ps4-0133", "00f8e960", "fetch_shader_size"), ("ps4-0133", "00f8e9d0", "fetch_shader_generate")]
CASES = 4000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("fetch_shader_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/fetch_shader.cpp"])
        lib.recon_plan.argtypes = [C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p, C.c_uint8, C.c_uint8]
        lib.recon_write.argtypes = [C.c_void_p, C.c_void_p]
        lib.recon_size.argtypes = [C.c_void_p]
        lib.recon_size.restype = C.c_uint64
        lib.recon_generate.argtypes = [C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p]
        with replay.map_image(eboot) as mem:
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            plan = mem.function(0xf82fe0, None, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p, C.c_uint8, C.c_uint8)
            write = mem.function(0xf83180, None, C.c_void_p, C.c_void_p)
            size = mem.function(0xf8e960, C.c_uint64, C.c_void_p)
            generate = mem.function(0xf8e9d0, None, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p)
            rng = random.Random(53)
            for case in range(CASES):
                inputs = rng.randrange(0, 17)
                slots = rng.randrange(0, 8)
                header = bytearray(0x28 + slots * 4 + inputs * 4 + 16)
                for i in range(0, 0x28, 4):
                    struct.pack_into("<I", header, i, rng.getrandbits(32))
                header[3] = slots
                header[0x24] = inputs
                header[0x27] = rng.choice([0, rng.getrandbits(8)])
                for k in range(slots):
                    header[0x28 + 4 * k:0x2c + 4 * k] = bytes([rng.choice([0x17, rng.getrandbits(8)]), rng.getrandbits(8),
                                                               rng.getrandbits(8), rng.getrandbits(8)])
                for k in range(inputs):
                    o = 0x28 + slots * 4 + 4 * k
                    header[o:o + 4] = bytes([rng.getrandbits(8), rng.getrandbits(8), rng.randrange(1, 5), 0])
                hbuf = (C.c_uint8 * len(header)).from_buffer_copy(header)
                steps = (C.c_uint32 * 32)(*[rng.randrange(4) for _ in range(32)])
                step = C.addressof(steps) if rng.random() < 0.5 else None
                res = []
                for side in ("orig", "recon"):
                    out = (C.c_uint32 * 256)()
                    obj = (C.c_uint32 * 4)(0xAAAAAAAA, 0xBBBBBBBB, 0, 0)
                    n = (size if side == "orig" else lib.recon_size)(C.addressof(hbuf))
                    (generate if side == "orig" else lib.recon_generate)(C.addressof(out), C.addressof(obj), C.addressof(hbuf), step)
                    res.append((n, bytes(out), bytes(obj)))
                if res[0] != res[1]:
                    raise AssertionError(("generate", case, inputs, slots, res[0][0], res[1][0]))
                # the plan and the writer directly: random build records, remap tables included
                regs = (C.c_uint32 * 4)(*[rng.getrandbits(32) for _ in range(4)])
                vb, ib = rng.choice([0, rng.getrandbits(8)]), rng.choice([0, rng.getrandbits(8)])
                remap = (C.c_uint32 * 16)(*[rng.randrange(256) for _ in range(16)])
                res = []
                for side in ("orig", "recon"):
                    b = (C.c_uint8 * 0x40)()
                    (plan if side == "orig" else lib.recon_plan)(C.addressof(b), C.addressof(regs), inputs, step, vb, ib)
                    planned = bytes(b)
                    struct.pack_into("<H", b, 2, rng.getrandbits(16) if False else case & 3)
                    b[0x18] = inputs
                    struct.pack_into("<I", b, 0x1c, slots)
                    struct.pack_into("<Q", b, 0x20, C.addressof(hbuf) + 0x28 + slots * 4)
                    struct.pack_into("<Q", b, 0x28, C.addressof(hbuf) + 0x28)
                    if case % 3 == 0:
                        struct.pack_into("<I", b, 0x30, case % 17)
                        struct.pack_into("<Q", b, 0x38, C.addressof(remap))
                    out = (C.c_uint32 * 256)()
                    (write if side == "orig" else lib.recon_write)(C.addressof(out), C.addressof(b))
                    res.append((planned, bytes(out)))
                if res[0] != res[1]:
                    raise AssertionError(("plan/write", case, res[0][0].hex(), res[1][0].hex()))
            print(f"fetch_shader_plan, fetch_shader_write, fetch_shader_size, fetch_shader_generate: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
