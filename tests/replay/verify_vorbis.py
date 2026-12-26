"""external_libraries/wwise/vorbis.cpp against the originals (native replay, replay.py), and its AVX2 overrides (P0150).

The original, the reconstruction and the override get the same block and must leave the same bits, also around it:
the inverse transform of 64 to 4096 samples, the overlap of every pair of block sizes the game has a window for (any
part of it, 1 to 8 channels), the floor's curves, and codewords through random trees in each form a codebook has, up to
the last byte of a page.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00f30690", "floor_apply"), ("ps4-0133", "00f30870", "mdct_backward"),
             ("ps4-0133", "00f318c0", "mdct_keep_right"), ("ps4-0133", "00f318f0", "mdct_unroll_lap"),
             ("ps4-0133", "00f329e0", "book_entry"), ("ps4-0133", "00f32bd0", "book_values"),
             ("ps4-0133", "00f32d00", "book_add"), ("ps4-0133", "00f32db0", "book_add_stereo")]
CASES = {"mdct": (0xf30870, 28000), "keep": (0xf318c0, 20000), "lap": (0xf318f0, 40000), "floor": (0xf30690, 40000),
         "book": (0, 80000)}
MEMSET = 0x12aa980  # its import stub
GUARD = 0x1a1f100  # the stack guard's slot


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("vorbis_probe.cpp", tmp, ["external_libraries/wwise/vorbis.cpp",
                                                     "../enhanced/external_libraries/wwise/vorbis.cpp"])
        lib.probe_report.restype = C.c_char_p
        lib.probe_memset.restype = C.c_uint64
        with replay.map_image(eboot) as mem:
            mem[MEMSET:MEMSET + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_memset()) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            for name, (va, cases) in CASES.items():
                probe = getattr(lib, "probe_" + name)
                probe.restype, probe.argtypes = C.c_uint64, [C.c_uint64] * 3
                if bad := probe(mem.addr + va, 7, cases):
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
                print(f"{name}: {cases} cases identical, src and enhanced", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
