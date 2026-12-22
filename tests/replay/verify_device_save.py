"""engine/gfx/device_context.cpp (device_save_state, 007db900) against the original (native replay, replay.py).

The libc memcpy import is hooked to the host's. Each case fills a device, its sampler and texture objects (each slot bound or null), its context, the
context's block, its globals and the saved state with random bytes; both sides save, and the saved state
must be the same byte for byte. The enhanced save (P0062, P0091) leaves the same but for the depth target's fill
reference (+0x138) and the console context's parts (+0x1788 on), which it leaves alone.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007db900", "device_save_state")]
CASES = 400
GUARD = 0x01a1f100
MEMCPY = 0x012aa7c0


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("device_save_probe.cpp", tmp, ["evil/shared/engine/source/engine/gfx/device_context.cpp",
                                                          "../enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp"], trap_native=True)
        for f in ("probe_saved", "probe_saved_size", "probe_device", "probe_memcpy_fn"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        with replay.map_image(eboot) as mem:
            mem[MEMCPY:MEMCPY + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_memcpy_fn()) + b"\xff\xe0"  # (the libc import)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            orig = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(mem.addr + 0x7db900)
            saved = (C.c_uint8 * lib.probe_saved_size()).from_address(lib.probe_saved())
            rng = random.Random(31)
            for case in range(CASES):
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "recon", "enhanced"):
                    lib.probe_case(seed)
                    before = bytes(saved)
                    if side == "orig": orig(lib.probe_saved(), lib.probe_device())
                    elif side == "recon": lib.recon_save()
                    else: lib.enhanced_save()
                    results.append(bytes(saved))
                if results[0] != results[1]:
                    a, b, _ = results
                    raise AssertionError((case, [hex(i) for i in range(len(a)) if a[i] != b[i]][:16]))
                expect = results[0][:0x138] + struct.pack("<I", 0x5A5A1234) + results[0][0x13C:0x1788] + before[0x1788:]
                if results[2] != expect:
                    raise AssertionError(("enhanced", case, [hex(i) for i in range(len(expect)) if results[2][i] != expect[i]][:16]))
            print(f"device_save_state (enhanced): {CASES} cases, nothing taken from the console context", flush=True)
            print(f"device_save_state: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
