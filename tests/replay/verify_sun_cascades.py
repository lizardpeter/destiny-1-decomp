"""engine/gfx/sun_cascades.cpp: the cascades' copy for a frame (0088ca60) against the original, and the plane each
cascade's casters begin at in the enhanced one (P0235)."""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0088ca60", "sun_cascades_to_frame")]
FILE = "evil/shared/engine/source/engine/gfx/sun_cascades.cpp"


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as image:
        lib = replay.build("sun_cascades_probe.cpp", tmp, [FILE, "../enhanced/" + FILE])
        guard = C.c_uint64(0x88ca60)
        struct.pack_into("<Q", image.view, 0x1a1f100, C.addressof(guard))
        for at, stand_in in ((0x76040, lib.frame_memory), (0x12aa7c0, lib.copy)):  # (the second: its import of memcpy)
            stand_in.restype = C.c_void_p
            image.view[at:at + 12] = b"\x48\xb8" + struct.pack("<Q", stand_in()) + b"\xff\xe0"  # mov rax, it; jmp rax
        if bad := lib.check_copy(C.c_uint64(image.addr + 0x88ca60), 20_000):
            raise AssertionError(f"sun_cascades_to_frame case {bad - 1} differs")
        print("sun_cascades_to_frame: 20,000 cases identical", flush=True)
        most = C.c_float()
        if bad := lib.check_plane(20_000, C.byref(most)):
            raise AssertionError(f"case {bad - 1}: casters of what the cascade shades are cut off")
        if not most.value < .05:
            raise AssertionError(f"the plane is up to {most.value:.2f} of a cascade's depth too near")
        print(f"where casting begins: 20,000 cameras, never past the cascade, at most {most.value:.4f} of its depth before it")


if __name__ == "__main__":
    main(sys.argv[1])
