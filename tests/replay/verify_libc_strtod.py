"""native/src/pc_libc_strtod.cpp (libc.prx's text-to-double conversion, ported) against libc.prx's own strtod
and _Stod (native replay, replay.py: map_libc).

The probe generates each numeral from a seed (decimal forms of every shape and length, the shortest and longer
forms of random doubles, values halfway between doubles, numbers at the subnormal and overflow limits, hex
numerals, the infinity and NaN forms, garbage; white space, signs and trailing text) and runs libc.prx's
strtod (0x14dc0), or its _Stod (0x1a530) with a random power of ten, beside the port: the result's bits, the
end pointer and errno must be identical. Then the arithmetic alone, as strtod's numerals do not reach all of
it: the double-based _Xp_setw / _Xp_addh / _Xp_mulh / _Xp_mulx / _Xp_getw on random operation sequences (adds
far above and below, cancelling, infinities, NaNs, subnormals; places, sentinels past n, scratch, errno, the
x87 invalid flag) and _Dscale on random doubles and exponents around each limit. These are C library functions, not the executable's: no record.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = []
STRTOD = 0x14dc0
STOD = 0x1a530
ERROR_SLOT = 0xb4670  # libc.prx's __error import
RUNS = [(1, 400000), (2, 400000)]
XP = (0x2ea60, 0x2ebc0, 0x2f010, 0x2f390, 0x2e9b0)  # _Xp_setw, _Xp_addh, _Xp_mulh, _Xp_mulx, _Xp_getw
DSCALE = 0x20b50
XP_RUNS = [(1, 400000)]
SCALE_RUNS = [(1, 400000)]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("libc_strtod_probe.cpp", tmp, ["../native/src/pc_libc_strtod.cpp"])
        lib.probe_libc_error_fn.restype = C.c_uint64
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64] * 4
        lib.probe_report.restype = C.c_char_p
        with replay.map_libc(eboot) as mem:
            struct.pack_into("<Q", mem.view, ERROR_SLOT, lib.probe_libc_error_fn())
            total = 0
            for seed, count in RUNS:
                bad = lib.probe_run(mem.addr + STRTOD, mem.addr + STOD, seed, count)
                if bad:
                    raise AssertionError(f"case {bad - 1} of seed {seed}:\n" + lib.probe_report().decode("latin-1"))
                total += count
            print(f"libc strtod: {total} conversions identical to libc.prx's strtod / _Stod", flush=True)
        xp = replay.build("libc_xpd_probe.cpp", tmp, ["../native/src/pc_libc_strtod.cpp"])
        xp.probe_libc_error_fn.restype = C.c_uint64
        xp.probe_xp.restype = C.c_uint64
        xp.probe_xp.argtypes = [C.c_uint64] * 7
        xp.probe_scale.restype = C.c_uint64
        xp.probe_scale.argtypes = [C.c_uint64] * 3
        xp.probe_report.restype = C.c_char_p
        with replay.map_libc(eboot) as mem:
            struct.pack_into("<Q", mem.view, ERROR_SLOT, xp.probe_libc_error_fn())
            total = 0
            for seed, count in XP_RUNS:
                bad = xp.probe_xp(*(mem.addr + a for a in XP), seed, count)
                if bad:
                    raise AssertionError(f"_Xp case {bad - 1} of seed {seed}:\n" + xp.probe_report().decode("latin-1"))
                total += count
            print(f"libc strtod: {total} extended-precision sequences identical to libc.prx's double _Xp_*", flush=True)
            total = 0
            for seed, count in SCALE_RUNS:
                bad = xp.probe_scale(mem.addr + DSCALE, seed, count)
                if bad:
                    raise AssertionError(f"_Dscale case {bad - 1} of seed {seed}:\n" + xp.probe_report().decode("latin-1"))
                total += count
            print(f"libc strtod: {total} scalings identical to libc.prx's _Dscale", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
