"""engine/gfx/render_target_records.cpp (render_target_select_slice, 0081a2a0) against the original (native
replay, replay.py).

Each case fills a record with random bytes and selects a random slice (any 32-bit value, the setter keeps
11 bits of it); both sides run the original's view-word setter (00f82410) and must leave the same record.
"""
import ctypes as C
import random
import sys

import replay

FUNCTIONS = [("ps4-0133", "0081a2a0", "render_target_select_slice")]
CASES = 20000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("render_target_slice_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/render_target_records.cpp"])
        lib.probe_record.restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.recon_select.argtypes = [C.c_uint32]
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, C.c_void_p, C.c_uint32)(mem.addr + 0x81a2a0)
            rec = (C.c_uint8 * 0x100).from_address(lib.probe_record())
            rng = random.Random(31)
            for case in range(CASES):
                seed, slice_ = rng.getrandbits(64), rng.choice([rng.getrandbits(32), rng.randrange(64)])
                results = []
                for side in ("orig", "recon"):
                    lib.probe_case(seed)
                    if side == "orig": orig(lib.probe_record(), slice_)
                    else: lib.recon_select(slice_)
                    results.append(bytes(rec))
                if results[0] != results[1]:
                    raise AssertionError((case, hex(slice_), [hex(i) for i in range(0x100) if results[0][i] != results[1][i]]))
            print(f"render_target_select_slice: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
