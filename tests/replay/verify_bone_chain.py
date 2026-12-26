"""Animated component pose reconstruction (0031d650) against the executable."""
import ctypes as C
import struct
import sys

import replay

CASES = 20_000
FUNCTIONS = [("ps4-0133", "0031d650", "fill_bone_chain")]
PATH = "evil/shared/engine/source/omaha/animation/bone_chain.cpp"


def setup(image):
    struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0xffffffff)
    struct.pack_into("<4f", image.view, 0x01ac63c0, .5, .5, .5, .5)


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("bone_chain_probe.cpp", tmp, [PATH, "../enhanced/" + PATH])
        lib.check_chain.argtypes = [C.c_void_p, C.c_uint]
        lib.check_chain.restype = C.c_char_p
        setup(image)
        if error := lib.check_chain(image.addr + 0x0031d650, CASES):
            raise AssertionError(error.decode())
        # Before the mask is initialised, exercise the bitwise path too.
        struct.pack_into("<4I", image.view, 0x01ac62b0, 0, 0, 0, 0)
        if error := lib.check_chain(image.addr + 0x0031d650, 500):
            raise AssertionError("zero mask: " + error.decode())
        print(f"bone chain: {CASES:,} ranges and 500 pre-initialization cases matched in both implementations")


if __name__ == "__main__":
    main(sys.argv[1])
