"""engine/gfx/display_gamma.cpp (display_gamma 007da6f0, display_gamma_apply 007e0d70) against the original (native
replay, replay.py): every brightness level, random gammas in their table, both answers of the console's calls. The
enhanced override (P0088) must hand the presenter the gamma the original sets.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "007da6f0", "display_gamma"), ("ps4-0133", "007e0d70", "display_gamma_apply")]
CASES = 4000
TABLE, LEVELS = 0x018dcc10, 7


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("display_gamma_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/gfx/display_gamma.cpp",
            "../enhanced/evil/shared/engine/source/engine/gfx/display_gamma.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_gamma.restype = C.c_uint32
        lib.probe_gamma.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_apply.argtypes = [C.c_int, C.c_uint64, C.c_uint32, C.c_uint32, C.c_int32, C.POINTER(C.c_uint32 * 8)]
        with replay.map_image(eboot) as mem:
            for i, va in enumerate((0x012aba70, 0x012aba80)):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            own = bytes(mem[TABLE:TABLE + 4 * LEVELS])
            rng = random.Random(88)
            value, apply = mem.addr + 0x7da6f0, mem.addr + 0x7e0d70
            for case in range(CASES):
                if case < 100:
                    mem[TABLE:TABLE + 4 * LEVELS] = own
                else:
                    kind = rng.choice((0, 1, 2))
                    mem[TABLE:TABLE + 4 * LEVELS] = b"".join(
                        struct.pack("<f", rng.uniform(0.3, 12)) if kind == 0 else
                        struct.pack("<f", rng.choice((0.0, -1.0, 0.5, 10.0, 9.99999, 0.500001, float("inf"), float("nan"))))
                        if kind == 1 else struct.pack("<I", rng.getrandbits(32)) for _ in range(LEVELS))
                level = rng.randrange(LEVELS)
                a, b = lib.probe_gamma(value, level), lib.probe_gamma(0, level)
                assert a == b, (case, "gamma", hex(a), hex(b))
                port, result = rng.getrandbits(32), rng.choice((0, 0, -5, 1))
                logs = []
                for side in range(3):
                    out = (C.c_uint32 * 8)()
                    lib.probe_apply(side, apply, level, port, result, out)
                    logs.append(list(out))
                assert logs[0] == logs[1], (case, logs[0], logs[1])
                assert logs[2][0] == logs[0][0] and logs[2][3] == 1, (case, "enhanced", logs[0], logs[2])
            mem[TABLE:TABLE + 4 * LEVELS] = own
            print(f"display gamma: {CASES} cases identical, the enhanced override's gamma the same", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
