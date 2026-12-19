"""native/src/pc_libc_stdlib.h against libc.prx's own code (native replay, replay.py: map_libc).

rand / srand: the same sequence from the start state and after random seeds (libc.prx's state is its own
global, 0xb48b0). strcasecmp: the same result (-1 / 0 / 1) on random and case-varied byte strings, every
byte value included. The case tables: the same contents and the same layout, from the lower-case table's EOF
entry through the upper-case table's last (a negative index into the upper-case table reads the same). The
integer conversions (strtol, strtoll = _Stoll, strtoul, strtoull = _Stoull): the same value, end and errno on
generated numerals (bases 0, 2-36, signs, prefixes, white space, overflow, junk). qsort: the same
comparator calls in the same order (every pair of elements logged) and the same bytes after, on keyed arrays
(random, sorted, reversed, equal, organ pipe and sawtooth keys, many duplicates, element sizes 1 to 300) and
with comparators that answer at random (every branch: pivot rotations, insertion at the front) and McIlroy's
adversary (pivots near the bottom until the divisions run out: the heap sort). These are C library functions, not the executable's: no record.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = []
RAND, SRAND, STRCASECMP, LOWER, UPPER, QSORT = 0x203b0, 0x20440, 0x20450, 0x1c6b0, 0x1c6c0, 0x135f0
STRTOL, STRTOLL, STRTOUL, STRTOULL = 0x14e80, 0x14ea0, 0x14eb0, 0x1b7f0
ERROR_SLOT = 0xb4670  # libc.prx's __error import


def numerals(rng):
    digits = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
    for _ in range(40000):
        s = rng.choice(["", " ", "\t\n ", "\v\f\r"]) + rng.choice(["", "", "-", "+", "--"])
        s += rng.choice(["", "", "0", "0x", "0X", "0b"])
        s += "".join(rng.choice(digits[:rng.choice([2, 8, 10, 16, 36, 62])]) for _ in range(rng.choice([0, 1, 3, 8, 19, 20, 25, 40])))
        s += rng.choice(["", "", "z", " 1", ".", "-"])
        yield s.encode()
    for s in ["9223372036854775807", "9223372036854775808", "-9223372036854775808", "-9223372036854775809",
              "18446744073709551615", "18446744073709551616", "-1", "-18446744073709551615", "0x", "0x1g", ""]:
        yield s.encode()


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("libc_stdlib_probe.cpp", tmp)
        lib.probe_libc_error_fn.restype = C.c_uint64
        for f in ("native_lower", "native_upper", "native_strtoul"):
            getattr(lib, f).restype = C.c_uint64
        lib.native_strtol.restype = C.c_int64
        lib.native_strcasecmp.argtypes = [C.c_char_p, C.c_char_p]
        lib.native_srand.argtypes = [C.c_uint32]
        for f in ("native_strtol", "native_strtoul"):
            getattr(lib, f).argtypes = [C.c_char_p, C.POINTER(C.c_char_p), C.c_int32]
        with replay.map_libc(eboot) as mem:
            struct.pack_into("<Q", mem.view, ERROR_SLOT, lib.probe_libc_error_fn())
            f = lambda va, res, *args: C.CFUNCTYPE(res, *args)(mem.addr + va)
            rng = random.Random(212)

            # rand / srand
            o_rand, o_srand = f(RAND, C.c_int32), f(SRAND, None, C.c_uint32)
            for seed in [None] + [rng.getrandbits(32) for _ in range(200)]:
                if seed is not None: o_srand(seed), lib.native_srand(seed)
                for _ in range(500):
                    a, b = o_rand(), lib.native_rand()
                    if a != b: raise AssertionError(("rand", seed, a, b))

            # strcasecmp
            o_cmp = f(STRCASECMP, C.c_int32, C.c_char_p, C.c_char_p)
            cmps = 0
            for _ in range(60000):
                a = bytes(rng.choice([rng.randrange(1, 256), rng.choice(b"aAzZ@[`{")]) for _ in range(rng.randrange(0, 6)))
                b = bytes((c ^ 0x20) if rng.random() < 0.5 and chr(c).isalpha() and c < 128 else c for c in a)
                if rng.random() < 0.3: b = b[:rng.randrange(len(b) + 1)] + bytes([rng.randrange(1, 256)])
                x, y = o_cmp(a, b), lib.native_strcasecmp(a, b)
                if x != y: raise AssertionError(("strcasecmp", a, b, x, y))
                cmps += 1

            # the case tables: contents and layout
            o_lower, o_upper = f(LOWER, C.c_uint64)() , f(UPPER, C.c_uint64)()
            n_lower, n_upper = lib.native_lower(), lib.native_upper()
            if o_upper - o_lower != n_upper - n_lower: raise AssertionError(("table layout", o_upper - o_lower, n_upper - n_lower))
            span = o_upper - o_lower + 2 * 257
            if C.string_at(o_lower - 2, span) != C.string_at(n_lower - 2, span): raise AssertionError("table contents")

            # number conversions
            end_o, end_n = C.c_char_p(), C.c_char_p()
            ints = [(STRTOL, C.c_int64, lib.native_strtol), (STRTOLL, C.c_int64, lib.native_strtol),
                    (STRTOUL, C.c_uint64, lib.native_strtoul), (STRTOULL, C.c_uint64, lib.native_strtoul)]
            o_ints = [(f(va, res, C.c_char_p, C.POINTER(C.c_char_p), C.c_int32), native) for va, res, native in ints]
            conv = 0
            for s in numerals(rng):
                buf = C.create_string_buffer(s)
                base = rng.choice([0, 0, 10, 16, 2, 8, 36, rng.randrange(2, 37)])
                for o, native in o_ints:
                    lib.probe_libc_errno_set(0), lib.probe_errno_set(0)
                    a = o(buf, C.byref(end_o), base)
                    b = native(buf, C.byref(end_n), base)
                    ea, eb = lib.probe_libc_errno_get(), lib.probe_errno_get()
                    da = C.cast(end_o, C.c_void_p).value - C.addressof(buf)
                    db = C.cast(end_n, C.c_void_p).value - C.addressof(buf)
                    if (a & (2**64 - 1), da, ea) != (b & (2**64 - 1), db, eb):
                        raise AssertionError(("integer", hex(ints[o_ints.index((o, native))][0]), s, base, (a, da, ea), (b, db, eb)))
                    conv += 1
            # qsort
            lib.probe_compare_case.argtypes = [C.c_void_p, C.c_uint64, C.c_int, C.c_uint64]
            for fn in ("probe_compare_fn", "probe_compare_log", "probe_compare_calls"): getattr(lib, fn).restype = C.c_uint64
            lib.native_qsort.argtypes = [C.c_void_p, C.c_uint64, C.c_uint64]
            o_qsort = f(QSORT, None, C.c_void_p, C.c_uint64, C.c_uint64, C.c_uint64)
            sorts = calls = heap_like = 0
            for case in range(3000):
                size = rng.choice([4, 4, 8, 12, 16, 24, 1, 2, 300, 260])
                n = rng.choice([0, 1, 2, 5, 31, 32, 33, 40, 41, 42, 100, 257, 1000, rng.randrange(0, 3000)])
                pattern = rng.randrange(7)
                keys = []
                for i in range(n):
                    if pattern == 0: k = rng.randrange(1 << 31)
                    elif pattern == 1: k = rng.randrange(max(1, n // 8 + 1))
                    elif pattern == 2: k = i
                    elif pattern == 3: k = n - i
                    elif pattern == 4: k = 7
                    elif pattern == 5: k = min(i, n - i)
                    else: k = i % 9
                    keys.append(k)
                mode = rng.choice([0, 0, 1, 2, 3])  # keys, random answers, the adversary (3: with ties)
                if size < 8 and mode >= 2: mode = 1
                if size < 4: mode = 1
                random_cmp = mode == 1
                data = bytearray()
                for i, k in enumerate(keys):
                    e = bytearray(rng.getrandbits(8) for _ in range(size))
                    if size >= 4: e[0:4] = struct.pack("<i", k)
                    if size >= 8: e[4:8] = struct.pack("<I", i)
                    data += e
                seed = rng.getrandbits(64)
                results = []
                for side in ("orig", "native"):
                    buf = (C.c_uint8 * max(1, len(data))).from_buffer_copy(bytes(data) or b"\0")
                    lib.probe_compare_case(C.addressof(buf), seed, mode, n)
                    if side == "orig": o_qsort(C.addressof(buf), n, size, lib.probe_compare_fn())
                    else: lib.native_qsort(C.addressof(buf), n, size)
                    results.append((bytes(buf), lib.probe_compare_log(), lib.probe_compare_calls()))
                if results[0] != results[1]:
                    raise AssertionError(("qsort", case, n, size, pattern, mode, results[0][1:], results[1][1:], results[0][0] == results[1][0]))
                sorts += 1
                calls += results[0][2]
                heap_like += mode >= 2 and n > 40
            print(f"libc stdlib: qsort {sorts} sorts ({calls} comparator calls, {heap_like} against the adversary above 40), identical to libc.prx", flush=True)
            print(f"libc stdlib: rand 100,500 values, strcasecmp {cmps}, case tables, {conv} conversions identical to libc.prx", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
