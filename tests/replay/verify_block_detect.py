"""omaha/main/block_detect.cpp (the stall watch's thread, block_detect_thread 0092a3d0) against the original (native
replay, replay.py): the same looks, calls and watches over random stalls, ticks, pauses and limits, with the fatal
stop's handler and without one. The enhanced override (P0092) must never stop the game: each stall past its limit is
logged once, with the jobs that ran long, and its end.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0092a3d0", "block_detect_thread")]
CASES = 6000
PATCHED = [0x00933950, 0x000f57e0, 0x000f7690, 0x0092bda0, 0x0092bdd0, 0x008dd4e0, 0x000694d0, 0x010799f0, 0x012aa980,
           0x01079a10, 0x0092aea0, 0x01079a40, 0x00783940, 0x01079a30, 0x0005c750, 0x007850a0, 0x00068ea0, 0x00069780,
           0x01079c10]
NAMES = 0x0194b5a0


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("block_detect_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/main/block_detect.cpp",
            "../enhanced/evil/shared/engine/source/omaha/main/block_detect.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_enhanced.argtypes = [C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            names = [C.create_string_buffer(n) for n in (b"networking", b"networking_async", b"mainloop", b"submit")]
            struct.pack_into("<4Q", mem.view, NAMES, *(C.addressof(n) for n in names))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            seen = (C.c_uint64 * 3)()
            for case in range(CASES):
                if lib.probe_faithful(mem.addr + 0x92a3d0, case, seen):
                    raise AssertionError(f"case {case}: " + lib.probe_report().decode())
            assert all(seen), list(seen)
            ends, by_flags = 0, [0, 0, 0]
            for case in range(CASES):
                log = lib.probe_enhanced(case).decode()
                assert "FATAL" not in log and "PRINT" not in log and log.endswith("= 0\n"), (case, log[-400:])
                open_stalls = set()
                for line in log.splitlines():
                    if m := re.fullmatch(r"LOG stall: (\w+) hasn't moved for (\d+) ms \(limit (\d+); world state state 7; "
                                         r"running: job9 250 ms\)", line):
                        assert m[1] not in open_stalls and int(m[2]) >= int(m[3]) > 0, (case, line)
                        open_stalls.add(m[1])
                        by_flags[case % 3] += 1
                    elif m := re.fullmatch(r"LOG stall: (\w+) goes on after (\d+) ms", line):
                        assert m[1] in open_stalls, (case, line)
                        open_stalls.remove(m[1])
                        ends += 1
                    else:
                        assert not line.startswith("LOG"), (case, line)
            assert ends and all(by_flags), by_flags
            print(f"block detect: {CASES} runs identical ({seen[0]} with a fatal stop, {seen[1]} of them without a "
                  f"handler, {seen[2]} with a report); enhanced: {sum(by_flags)} stalls survived, {ends} seen to end", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
