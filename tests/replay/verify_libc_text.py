"""native/src/pc_libc_scanf.cpp, pc_libc_wprintf.cpp and pc_libc_text.cpp (libc.prx's scanner, wide formatter
and calendar, ported) against libc.prx's own code (native replay, replay.py: map_libc).

The probe generates each case from a seed. sscanf: a format of literals, white space and conversions of every
letter with '*', widths, precisions, '.*', qualifiers and scan sets, and a text made for it, sometimes cut short
or not matching; libc.prx's sscanf (0x148b0) and the import beside it must store the same bytes and give the
same result and errno. vswprintf (0x168d0): formats and System V va_lists as in verify_libc_printf.py, with
16-bit text, multibyte %s, and buffers of 0-23 characters or ample; swprintf (0x150e0) entered with a mixed
argument list in registers and on the stack. gmtime, localtime, asctime and ctime over times from before 1900 to
the ends of the range, with random time zones and field values; localtime through the import against libc.prx's
given the PC's zone, and against the PC's own clock. _Syserror_map's texts and _Flt's bytes.

libc.prx's constraint handler (0xf740: a message on its own stderr) is replaced by a function that returns what
its new line's fputc does; the cases that reach it (a null argument) are a small run of their own, and only
their results are compared. Not generated: a wide %s / %c / %[ with a precision and no width, which, once
the precision runs out, reads the next character two thousand million times. These are C library functions, not the executable's: no record.
"""
import ctypes as C
import os
import struct
import sys

import replay

FUNCTIONS = []
ERROR_SLOT, TLS_SLOT, TIMEZONE_SLOT = 0xb4670, 0xb46b0, 0xb46b8  # libc.prx's imports
CONSTRAINT = 0xf740
SSCANF, VSWPRINTF, SWPRINTF = 0x148b0, 0x168d0, 0x150e0
TIME = (0x12750, 0x12a20, 0xaa90, 0xaea0)  # gmtime, localtime, asctime, ctime
SYSERROR, FLT = 0x5c780, 0x80100
SCAN_RUNS = [(1, 600000), (2, 600000)]
NULL_CASES = 2000
PRINT_RUNS = [(1, 600000, 0), (3, 400000, 0), (2, 300000, 1)]  # (seed, cases, positional)
SWPRINTF_CASES = 100000
TIME_CASES = 400000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("libc_text_probe.cpp", tmp, [f"../native/src/pc_libc_{f}.cpp"
                                                        for f in ("text", "scanf", "wprintf", "printf", "strtod")])
        lib.probe_import.restype = C.c_uint64
        lib.probe_report.restype = C.c_char_p
        for name, args in (("scan", [C.c_uint64] * 3 + [C.c_int, C.POINTER(C.c_uint64)]),
                           ("print", [C.c_uint64] * 3 + [C.c_int]), ("swprintf", [C.c_uint64] * 3),
                           ("time", [C.c_uint64] * 6), ("constants", [C.c_uint64] * 2)):
            f = getattr(lib, "probe_" + name)
            f.restype, f.argtypes = C.c_uint64, args

        def check(what, bad):
            if bad:
                raise AssertionError(f"{what}, case {bad - 1}:\n" + lib.probe_report().decode("utf-8", "replace"))

        with replay.map_libc(eboot) as mem:
            for i, slot in enumerate((ERROR_SLOT, TLS_SLOT, TIMEZONE_SLOT)):
                struct.pack_into("<Q", mem.view, slot, lib.probe_import(i))
            mem[CONSTRAINT:CONSTRAINT + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_import(3)) + b"\xff\xe0"
            stored = C.c_uint64()
            for seed, count in SCAN_RUNS:
                check(f"sscanf seed {seed}", lib.probe_scan(mem.addr + SSCANF, seed, count, 0, C.byref(stored)))
            scans = sum(n for _, n in SCAN_RUNS)
            print(f"libc text: {scans} sscanf calls identical to libc.prx's ({stored.value} values stored)", flush=True)
            sys.stderr.flush()
            saved, null = os.dup(2), os.open(os.devnull, os.O_WRONLY)  # (the port writes the messages to stderr)
            os.dup2(null, 2)
            try:
                bad = lib.probe_scan(mem.addr + SSCANF, 9, NULL_CASES, 1, C.byref(stored))
            finally:
                os.dup2(saved, 2), os.close(saved), os.close(null)
            check("sscanf with null arguments", bad)
            print(f"libc text: {NULL_CASES} sscanf calls with null arguments identical", flush=True)
            for seed, count, positional in PRINT_RUNS:
                check(f"vswprintf seed {seed}", lib.probe_print(mem.addr + VSWPRINTF, seed, count, positional))
            print(f"libc text: {sum(n for _, n, _ in PRINT_RUNS)} vswprintf calls identical to libc.prx's", flush=True)
            check("swprintf", lib.probe_swprintf(mem.addr + SWPRINTF, 1, SWPRINTF_CASES))
            print(f"libc text: {SWPRINTF_CASES} swprintf calls identical to libc.prx's", flush=True)
            check("time", lib.probe_time(*(mem.addr + a for a in TIME), 1, TIME_CASES))
            print(f"libc text: {TIME_CASES} times identical in libc.prx's gmtime, localtime and asctime, "
                  f"{(TIME_CASES + 15) // 16} in ctime and through the PC's zone", flush=True)
            check("constants", lib.probe_constants(mem.addr + SYSERROR, mem.addr + FLT))
            print("libc text: _Syserror_map's texts for -3000..4999 and _Flt identical to libc.prx's", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
