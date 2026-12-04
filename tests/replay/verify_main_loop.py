"""engine/frame/main_loop.cpp against the original (native replay, replay.py).

Every callee of main_loop (00594460) is hooked to a recorder; the time control, scheduler, frame-info handle and
tag table point at probe data, and the loop's shared flags (026bcd30-026bcd44 and the bytes it reads) are set per
case. Each case runs a random number of iterations (system flags, stage graphs free or busy, jobs done or not,
mode 0/1/2 pacing, suspend and resume) and then a shutdown, which ends the loop. Both sides must make the same
calls with the same arguments in the same order (the clock advances by the TSC recorder) and leave the same
probe memory, shared flags and thread-local flag.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00594460", "main_loop")]
HOOKS = [0x0672a0, 0x0c59d0, 0x752710, 0x752730, 0x0014d0, 0x0c72b0, 0x592900, 0x069780, 0x7e9a10, 0x23cec0,
         0x0fba50, 0x593970, 0x23ab00, 0x000380, 0x0fb630, 0x5928e0, 0x23ce80, 0x592920, 0x5938e0, 0x0f8210,
         0x0c6fc0, 0x0fb400, 0x0fb6e0, 0x0fb5c0, 0xae3640, 0x592670, 0x592650, 0x592690, 0xae8a40, 0x1d2800,
         0xae8710, 0xae8040, 0xae3a40, 0xae8060, 0xae8370, 0xae81d0, 0xae8a50, 0x0f4f80]
SHARED = (0x026bcd30, 0x026bcd34, 0x026bcd38, 0x026bcd3c, 0x026bcd40, 0x026bcd44)
CASES = 1500


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("main_loop_probe.cpp", tmp, ["evil/shared/engine/source/engine/frame/main_loop.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "probe_tc", "probe_sched", "probe_handle",
                     "probe_table_ptr"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_tls_offset.restype = C.c_int64
        lib.probe_case.argtypes = [C.c_uint64, C.c_uint32]
        lib.probe_log.restype = C.c_uint32
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None)(mem.addr + 0x594460)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x026bcd08, lib.probe_tc())
            struct.pack_into("<Q", mem.view, 0x026bcd18, lib.probe_sched())
            struct.pack_into("<Q", mem.view, 0x026bcd10, lib.probe_handle())
            struct.pack_into("<Q", mem.view, 0x01a238a0, lib.probe_table_ptr())
            struct.pack_into("<q", mem.view, 0x01a1f418, lib.probe_tls_offset())
            pm, size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * size).from_address(pm)
            out = (C.c_uint64 * (1 << 16))()
            rng = random.Random(9)
            frames = 0
            for case in range(CASES):
                seed = rng.getrandbits(64)
                iterations = rng.randrange(1, 40)
                shared = [rng.choice((0, 0, 1)) for _ in SHARED]
                shared[0] = 0
                shared[2] = 0  # 026bcd38 (suspend acknowledged) starts clear: see B0009 in the probe
                state = dict(vblank=rng.getrandbits(36), e0=rng.choice((0, 1)), e1=rng.choice((0, 1)),
                             aad=rng.choice((0, 1)), dd0=rng.getrandbits(32), d12ad=rng.getrandbits(8),
                             c0=rng.getrandbits(64), c8=rng.getrandbits(64), graphs=[rng.getrandbits(32) for _ in range(3)])
                results = []
                for side in (orig, lib.recon):
                    lib.probe_case(seed, iterations)
                    for va, v in zip(SHARED, shared):
                        struct.pack_into("<I", mem.view, va, v)
                    struct.pack_into("<q", mem.view, 0x026bcd28, state["vblank"])
                    mem.view[0x026bcce0] = state["e0"]
                    mem.view[0x026bcce1] = state["e1"]
                    mem.view[0x018dcaad] = state["aad"]
                    struct.pack_into("<I", mem.view, 0x026bcdd0, state["dd0"])
                    mem.view[0x025d12ad] = state["d12ad"]
                    struct.pack_into("<QQ", mem.view, 0x025d11c0, state["c0"], state["c8"])
                    for va, g in zip((0x026c6fd0, 0x026ec3a0, 0x026ec43c), state["graphs"]):
                        struct.pack_into("<I", mem.view, va, g)
                    side()
                    n = lib.probe_log(out)
                    flags = [struct.unpack_from("<I", mem.view, va)[0] for va in SHARED]
                    results.append((list(out[:n]), bytes(probe), flags))
                if results[0] != results[1]:
                    (la, ma, fa), (lb, mb, fb) = results
                    k = next((i for i in range(min(len(la), len(lb))) if la[i] != lb[i]), min(len(la), len(lb)))
                    raise AssertionError((case, "iterations", iterations, "log", len(la), len(lb), k,
                                          [hex(x) for x in la[max(0, k - 14):k + 6]], [hex(x) for x in lb[max(0, k - 14):k + 6]],
                                          "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6], "shared", fa, fb))
                frames += results[0][0].count(12)
            print(f"main_loop: {CASES} cases identical (about {frames} frame starts)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
