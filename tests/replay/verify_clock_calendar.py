"""Cached rates, per-thread wrap extension, UTC/local fields and all date formatting modes.

Replay checks the exact formatting arguments and literal VAs. Clock providers are deterministic
and the thread-relative slot points to test-owned storage, never into host TLS.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00068e90", "clock_cached_frequency"),
    ("ps4-0133", "00068ea0", "clock_cached_ticks_per_ms"),
    ("ps4-0133", "00069310", "clock_origin_initialize"),
    ("ps4-0133", "00069340", "clock_format_now"),
    ("ps4-0133", "000694d0", "clock_elapsed_ms_extended"),
    ("ps4-0133", "00069780", "clock_read_counter"),
    ("ps4-0133", "000898f0", "clock_format_timestamp"),
    ("ps4-0133", "00089970", "clock_format_calendar"),
    ("ps4-0133", "00089bb0", "clock_compare_timestamps"),
    ("ps4-0133", "00089c60", "clock_calendar_fields"),
]


def entries(lib):
    return [
        (lib.recon_frequency, C.c_uint64),
        (lib.recon_per_ms, C.c_int64),
        (lib.recon_init, None),
        (lib.recon_now, None, C.c_int32, C.c_void_p, C.c_int32),
        (lib.recon_elapsed, C.c_uint64),
        (lib.recon_read, C.c_uint64),
        (lib.recon_stamp, C.c_void_p, C.c_void_p, C.c_int32, C.c_int32, C.c_void_p, C.c_int32),
        (lib.recon_format, C.c_void_p, C.c_void_p, C.c_int32, C.c_void_p, C.c_int32),
        (lib.recon_compare, C.c_int32, C.c_void_p, C.c_void_p),
        (lib.recon_calendar, C.c_bool, C.c_void_p, C.c_int32, C.c_void_p),
    ]


CASES = 1536
START = 0x01a23850
END = START + 40


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("clock_calendar_probe.cpp", tmp, ["evil/shared/engine/source/engine/platform/clock_calendar.cpp"])
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, entries(lib), strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))
        lib.probe_thread.restype = C.c_void_p
        lib.format_log.restype = C.c_void_p
        lib.clear_format_log.restype = None
        arena = C.create_string_buffer(256)
        base = C.addressof(arena)
        stamp, other, fields, dest, tm = (base + i for i in (0, 8, 16, 48, 144))
        guard = C.c_uint64(0x1778)
        struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
        hooks, trace = [], []

        def install(va, fn):
            mem[va:va + 14] = b"\xff\x25\0\0\0\0" + struct.pack("<Q", C.cast(fn, C.c_void_p).value)

        def hook(va, fn, result, *types):
            callback = C.CFUNCTYPE(result, *types)(fn)
            hooks.append(callback)
            install(va, callback)

        def current():
            trace.append(("clock", bytes(mem[START:END])))
            return raw_ms

        def read():
            trace.append("tsc")
            return ticks

        def wall(ptr):
            trace.append("wall")
            ptr[0] = timestamp

        def convert(utc, ptr):
            trace.append(("UTC" if utc else "local", ptr[0]))
            return tm if available else None

        def copy(out, source, size):
            trace.append(("copy", out, source - mem.addr, size))
            if size > 0:
                C.memset(out, 0, size)
            return out

        p64 = C.POINTER(C.c_int64)
        hook(0x697a0, current, C.c_uint64)
        hook(0x68e80, read, C.c_uint64)
        hook(0x89bf0, wall, None, p64)
        hook(0x012aab80, lambda ptr: convert(True, ptr), C.c_void_p, p64)
        hook(0x012aade0, lambda ptr: convert(False, ptr), C.c_void_p, p64)
        hook(0x65030, copy, C.c_void_p, C.c_void_p, C.c_void_p, C.c_int64)
        install(0x652e0, lib.capture_format)

        rng = random.Random(0x69340)
        for case in range(CASES):
            state = bytearray(rng.randbytes(END - START))
            scratch = bytearray(rng.randbytes(len(arena)))
            ticks = rng.getrandbits(64)
            raw_ms = rng.getrandbits(64)
            freq = rng.choice((0, 999, 1000, 1600000000, (1 << 64) - 1, rng.getrandbits(64)))
            struct.pack_into("<Q", state, 8, freq)
            state[20] = rng.choice((0, 1, 255))
            origin = rng.choice((0, raw_ms & 0xffffffff, rng.getrandbits(32)))
            struct.pack_into("<I", state, 24, origin)
            slot = rng.choice((192, 208))
            offset = (base + slot - lib.probe_thread()) % (1 << 64)
            struct.pack_into("<Q", mem.view, 0x01a1f170, offset)
            previous = rng.choice((0, (1 << 64) - 1, (raw_ms - origin) & 0xffffffff, rng.getrandbits(64)))
            struct.pack_into("<Q", scratch, slot, previous)
            timestamp = rng.choice((-1000001, -999999, -1000, 0, 999999, 1000000, -(1 << 63), (1 << 63) - 1,
                                    rng.randint(-(1 << 63), (1 << 63) - 1)))
            struct.pack_into("<qq", scratch, 0, timestamp, rng.choice((timestamp, 0, -1, 1)))
            year = rng.choice((1899, 1900, 1999, 2000, 2026, 2100, 9999))
            hour = rng.choice((0, 1, 11, 12, 13, 23))
            struct.pack_into("<7h", scratch, 16, year, 12, 31, hour, 59, 58, 999)
            struct.pack_into("<6i", scratch, 144, 58, 59, hour, 31, 11, year - 1900)
            available = (case % 4) != 0
            mode, utc, size = rng.choice((-1, 0, 1, 2, 3)), rng.choice((0, 1, 5)), rng.randrange(1, 81)
            inputs = [(), (), (), (mode, dest, size), (), (), (stamp, utc, mode, dest, size),
                      (fields, mode, dest, size), (stamp, other), (stamp, utc, fields)]
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                pair = []
                for fn in (original, recon):
                    mem[START:END] = state
                    arena.raw = bytes(scratch)
                    lib.clear_format_log()
                    trace.clear()
                    result = fn(*args)
                    pair.append((result, trace.copy(), bytes(mem[START:END]), arena.raw,
                                 struct.unpack("<11Q", C.string_at(lib.format_log(), 88))))
                assert pair[0] == pair[1], (name, case, [(p[0], p[1], p[4]) for p in pair])
        print(f"clock_calendar: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
