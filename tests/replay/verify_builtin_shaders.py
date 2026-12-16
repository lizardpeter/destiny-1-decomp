"""engine/gfx/builtin_shaders.cpp (shader_blob_parse 00f8e910, builtin_vertex_shader 007e4fd0, builtin_pixel_shader
007e5120, builtin_fullscreen_shaders 007e5220) against the original (native replay).

Every embedded vertex and pixel shader binary the engine builds (their addresses from the callers), with the
engine and GPU allocators hooked to bump arenas that fail at a chosen call, and memset/memcpy hooked: both sides
must make the same allocations, return the same object and leave the same bytes in both arenas. The vertex
shader's fetch shader comes from the original generator on one side and its reconstruction on the other.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f8e910", "shader_blob_parse"), ("ps4-0133", "007e4fd0", "builtin_vertex_shader"),
             ("ps4-0133", "007e5120", "builtin_pixel_shader"), ("ps4-0133", "007e5220", "builtin_fullscreen_shaders")]
HOOKS = [0x0b49b0, 0x0b4a60, 0x12aa980, 0x12aa7c0]
VS = [0x018deff0, 0x018dfc4c, 0x018e0010, 0x018e05b8, 0x018e0914, 0x018e0fb8, 0x018e185c]
PS = [0x018df228, 0x018e24b0, 0x018e27b0, 0x018e2e1c, 0x018e3260, 0x018e3004, 0x018e28dc, 0x018e3410, 0x018e2a4c,
      0x018e2c10, 0x018e10c4, 0x018e1248, 0x018e1410, 0x018e1614, 0x018e1968, 0x018e1aa4, 0x018e1be0, 0x018e1d1c,
      0x018e21fc, 0x018e1fcc]


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("builtin_shaders_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/builtin_shaders.cpp",
                                                              "evil/shared/engine/source/engine/gfx/fetch_shader.cpp"])
        for f in ("probe_hook", "probe_arena", "probe_used", "probe_log"):
            getattr(lib, f).restype = C.c_uint64
        for f in ("recon_vs", "recon_ps"):
            getattr(lib, f).restype = C.c_uint64
            getattr(lib, f).argtypes = [C.c_uint64]
        lib.recon_fullscreen.argtypes = [C.c_void_p]
        with replay.map_image(eboot) as mem:
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            orig = {"vs": mem.function(0x7e4fd0, C.c_uint64, C.c_uint64), "ps": mem.function(0x7e5120, C.c_uint64, C.c_uint64),
                    "fs": mem.function(0x7e5220, None, C.c_void_p)}
            recon = {"vs": lib.recon_vs, "ps": lib.recon_ps, "fs": lib.recon_fullscreen}
            arenas = [(C.c_uint8 * (1 << 20)).from_address(lib.probe_arena(i)) for i in range(2)]
            cases = 0
            for kind, blobs in (("vs", VS), ("ps", PS), ("fs", [0])):
                for blob in blobs:
                    for fail in (-1, 0, 1):
                        results = []
                        for side in (orig, recon):
                            lib.probe_reset(fail)
                            if kind == "fs":
                                globals_ = (C.c_uint8 * 0x13400)()
                                device = (C.c_uint64 * 4)(C.addressof(globals_), 0, 0, 0)
                                side["fs"](C.addressof(device))
                                ret = bytes(globals_[0x132f0:0x13300])
                            else:
                                ret = side[kind](mem.addr + blob)
                            log = [lib.probe_log(i) for i in range(lib.probe_logged())]
                            results.append((ret, log, [bytes(a[:lib.probe_used(i)]) for i, a in enumerate(arenas)]))
                        if results[0] != results[1]:
                            raise AssertionError((kind, hex(blob), fail, results[0][0], results[1][0], results[0][1], results[1][1]))
                        cases += 1
            print(f"shader_blob_parse, builtin_vertex_shader, builtin_pixel_shader, builtin_fullscreen_shaders: {cases} cases identical",
                  flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
