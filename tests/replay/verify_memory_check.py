"""engine/memory/memory_check.cpp (memory_report_refresh 00058490, crc32_lanes_update_checked 002aec30,
hash_update_checked 002aed70, module_code_range 002aee30) against the original (native replay, replay.py).

The console kernel's virtual and protection query stubs, and the hash the second check feeds (0006d960), are
patched to the probe's stand-ins, whose answers come from the case's seed (regions of every kind and name,
names with and without "prx" and without a NUL, protection with and without the read bit, failures, ranges
that end anywhere): the original and the reconstruction must make the same calls (logged), return the same and
leave the report at 01a22e98 and the CRC lanes the same, byte for byte. The executable's segment words
(01a1f120..01a1f158) are random for each case, and the CRC table (built at run time, zero in the image) is the
CRC-32 one.

The enhanced overrides (P0072) are checked against the original: when every range is readable, and when the
first query fails (and the host says unreadable): the same result and lanes; the report the same segments,
with the host's module and committed bytes in place of the console's mappings.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00058490", "memory_report_refresh"), ("ps4-0133", "002aec30", "crc32_lanes_update_checked"),
             ("ps4-0133", "002aed70", "hash_update_checked"), ("ps4-0133", "002aee30", "module_code_range")]
CASES = 6000
GUARD = 0x01a1f100
REPORT = 0x01a22e98
SEGMENTS = 0x01a1f120
TABLE = 0x0265b090
# sceKernelVirtualQuery, sceKernelQueryMemoryProtection (their stubs), and the hash 0006d960; sceKernelGetModuleList,
# sceKernelGetModuleInfo, strcmp, strlen
STUBS = [0x012aab60, 0x012ab790, 0x0006d960, 0x012aac10, 0x012aac20, 0x012aa800, 0x000652b0]
ADDR = {0: 0x058490, 1: 0x2aec30, 2: 0x2aed70}


def crc_table():
    t = []
    for i in range(256):
        c = i
        for _ in range(8):
            c = (c >> 1) ^ (0xEDB88320 if c & 1 else 0)
        t.append(c)
    return struct.pack("<256I", *t)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("memory_check_probe.cpp", tmp, ["evil/shared/engine/source/engine/memory/memory_check.cpp",
                                                           "../enhanced/evil/shared/engine/source/engine/memory/memory_check.cpp"])
        for f in ("probe_fn", "probe_lanes", "probe_buf", "probe_log", "recon"):
            getattr(lib, f).restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_case.argtypes = [C.c_uint64, C.c_int, C.c_uint64, C.c_uint64]
        lib.recon.argtypes = [C.c_int, C.c_uint64, C.c_int64]
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            mem[TABLE:TABLE + 1024] = crc_table()
            lanes = (C.c_uint8 * 0x40).from_address(lib.probe_lanes())
            buf = lib.probe_buf()
            ft = C.CFUNCTYPE(C.c_uint64, C.c_uint64, C.c_uint64, C.c_int64)

            def state():
                return bytes(mem[REPORT:REPORT + 0x38]), bytes(lanes), lib.probe_log()

            def call_orig(which, a, n):
                f = ft(mem.addr + ADDR[which])
                if which == 0: return f(0, 0, 0) and 0
                if which == 1: return f(lib.probe_lanes(), a, n) & 0xffffffff
                return f(0x4000, a, n) & 0xffffffff

            rng = random.Random(69)
            checked, checked_e = [0] * 3, [0] * 3
            for case in range(CASES):
                which = case % 3
                seed = rng.getrandbits(64)
                n = rng.choice([0, -1, -5, 1, 2, rng.randrange(1, 64), rng.randrange(64, 500)])
                a = buf + rng.randrange(0, 8)
                mem[SEGMENTS:SEGMENTS + 64] = bytes(rng.getrandbits(8) for _ in range(64))
                modules, committed = rng.getrandbits(40), rng.getrandbits(36)
                for mode in (0, 1, 2):
                    results = []
                    for side in ("orig", "recon", "enhanced"):
                        if side == "enhanced" and mode == 0: continue
                        lib.probe_case(seed, mode, modules, committed)
                        mem[REPORT:REPORT + 0x38] = b"\xa5" * 0x38
                        if side == "orig": r = call_orig(which, a, n)
                        elif side == "recon": r = lib.recon(which, a, n)
                        else: r = lib.recon(which + 3, a, n)
                        results.append((r,) + state())
                    if results[0] != results[1]:
                        raise AssertionError(("faithful", case, which, mode, results[0][:3], results[1][:3]))
                    checked[which] += 1
                    if len(results) == 3:
                        o, e = results[0], results[2]
                        if which == 0:
                            seg = struct.unpack_from("<4q", o[1])
                            m = (1 << 64) - 1  # (64-bit arithmetic, as the code's)
                            want = struct.pack("<7Q", *(v & m for v in seg), modules, (sum(seg) + modules) & m,
                                               (0x120000000 - committed) & m)
                            if e[1] != want:
                                raise AssertionError(("enhanced report", case, mode, o[1].hex(), e[1].hex()))
                        elif (o[0], o[2]) != (e[0], e[2]):
                            # (the CRC lanes and result the same; the kernel's queries gone)
                            raise AssertionError(("enhanced", case, which, mode, o[:3], e[:3]))
                        checked_e[which] += 1
            lib.probe_module.argtypes = [C.c_uint64, C.c_int, C.c_uint64, C.c_int, C.c_void_p]
            for case in range(CASES):
                seed, name, out = rng.getrandbits(64), case % 6, []
                for side in range(3):
                    r = (C.c_uint64 * 4)()
                    lib.probe_module(mem.addr + 0x2aee30, side, seed, name, r)
                    out.append(list(r))
                if out[0] != out[1]:
                    raise AssertionError(("module_code_range", case, out))
                if out[2] != ([0, 0x800000000, 0x18d4394, 0] if name in (0, 2) else [0xa, 0, 0, 0]):
                    raise AssertionError(("module_code_range enhanced", case, out[2]))
            print(f"memory checks: {CASES} cases, faithful identical {checked}, enhanced checked {checked_e}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
