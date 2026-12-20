"""native/src/pc_libc_printf.cpp (libc.prx's formatted output, ported) against libc.prx's own vsnprintf
(native replay, replay.py: map_libc).

The probe generates each case from a seed (formats with literal text, UTF-8 and invalid bytes, every
conversion, flag, width, precision, '*', qualifier and n$ form, unknown letters and a format ending inside a
conversion; a System V va_list built by hand with each argument where the read rules put it: integers,
doubles of every kind, raw 80-bit long doubles, strings, wide strings, %n targets; output buffers of 0-7 bytes
or ample) and runs libc.prx's vsnprintf (0x16740) and the port on the same arguments: the bytes written, the
return value, what %n stored and errno must be identical. Then the extended-precision helpers alone against
libc.prx's _Xp_setw / _Xp_addh / _Xp_mulh / _Xp_mulx on random operation sequences (adds far above and below
the value, cancelling, infinities, NaNs; products by long doubles and extended values), place for place, with
errno and the x87 flags: the formatting cases never add a term far above the value, so this is what reaches
_Xp_addh's insertion path. These are C library functions, not the
executable's: no record.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = []
VSNPRINTF = 0x16740
ERROR_SLOT = 0xb4670  # libc.prx's __error import
XP = (0x2d340, 0x2d410, 0x2d880, 0x2dca0)  # _Xp_setw, _Xp_addh, _Xp_mulh, _Xp_mulx
XP_RUNS = [(1, 400000)]
RUNS = [(1, 800000, 0), (3, 800000, 0), (2, 400000, 1)]  # (seed, cases, positional)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("libc_printf_probe.cpp", tmp, ["../native/src/pc_libc_printf.cpp"])
        lib.probe_libc_error_fn.restype = C.c_uint64
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.c_uint64, C.c_int]
        lib.probe_report.restype = C.c_char_p
        with replay.map_libc(eboot) as mem:
            struct.pack_into("<Q", mem.view, ERROR_SLOT, lib.probe_libc_error_fn())
            total = 0
            for seed, count, positional in RUNS:
                bad = lib.probe_run(mem.addr + VSNPRINTF, seed, count, positional)
                if bad:
                    raise AssertionError(f"case {bad - 1} of seed {seed}:\n" + lib.probe_report().decode("utf-8", "replace"))
                total += count
            print(f"libc printf: {total} formatted outputs identical to libc.prx's vsnprintf", flush=True)
        xp = replay.build("libc_xp_probe.cpp", tmp, ["../native/src/pc_libc_printf.cpp"])
        xp.probe_libc_error_fn.restype = C.c_uint64
        xp.probe_xp.restype = C.c_uint64
        xp.probe_xp.argtypes = [C.c_uint64] * 6
        xp.probe_report.restype = C.c_char_p
        with replay.map_libc(eboot) as mem:
            struct.pack_into("<Q", mem.view, ERROR_SLOT, xp.probe_libc_error_fn())
            total = 0
            for seed, count in XP_RUNS:
                bad = xp.probe_xp(*(mem.addr + a for a in XP), seed, count)
                if bad:
                    raise AssertionError(f"_Xp case {bad - 1} of seed {seed}:\n" + xp.probe_report().decode("utf-8", "replace"))
                total += count
            print(f"libc printf: {total} extended-precision sequences identical to libc.prx's _Xp_*", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
