"""engine/platform/text_entry.cpp (the engine's text boxes on the console's keyboard dialog) against the original
(native replay, replay.py): the same calls and the same entry over random requests, answers and times. The enhanced
overrides (P0096) ask in a window of the PC's and never reach the console's dialog.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00295d80", "text_entry_tick"), ("ps4-0133", "00295f10", "text_entry_show"),
             ("ps4-0133", "00296010", "text_entry_close")]
CASES = 8000
PATCHED = [0x012ab710, 0x012ab720, 0x012ab730, 0x012ab740, 0x012ab750, 0x012aac40, 0x012aabf0, 0x000694d0, 0x00295b40, 0x00295f10]
SHOW, MEMSET = 0x00295f10, 0x012aa980
CONSOLE = ("status", "result", "term", "abort", "init", "user", "system")


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("text_entry_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/text_entry.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/text_entry.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        memset = C.cast(C.CDLL(None).memset, C.c_void_p).value
        with replay.map_image(eboot) as mem:
            whole = bytes(mem[SHOW:SHOW + 12])
            for va, fn in [*((va, lib.probe_fn(i)) for i, va in enumerate(PATCHED)), (MEMSET, memset)]:
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            stand_in = bytes(mem[SHOW:SHOW + 12])
            original = (C.c_uint64 * 3)(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                mem[SHOW:SHOW + 12] = whole if which == 1 else stand_in  # (the tick's test has a stand-in for it)
                seen = set()
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    seen.add(tuple(line.split()[0] for line in lib.probe_log(0).decode().splitlines()))
                ways = set()
                for case in range(CASES):
                    log = lib.probe_enhanced(which, case).decode()
                    lines = log.splitlines()
                    assert not any(line.startswith(CONSOLE) for line in lines), (name, case, log)
                    _, most, _, kind, _, empty, _, is_open = lines[-2].split()
                    typed = lines[-1][len("typed"):]
                    if which == 0:
                        ways.add(lines[0])
                        if lines[0].startswith("max"): assert is_open == "0", log  # none was open
                        elif lines[0] == "poll 0": assert len(lines) == 3 and is_open != "0", log  # still open: nothing happens
                        else:
                            assert lines[1] == "deliver 1 1", log
                            assert lines[2] == "text" + (typed if lines[0] == "poll 1" else ""), log
                            asked_again = lines[3] == "show again 1"
                            assert asked_again == (is_open != "0") and len(lines) == 5 + asked_again, log
                            ways.add(asked_again)
                    if which == 1:
                        assert lines[0] == f"window {min(int(most), 255)} {int(kind == '2')}", log
                        assert lines[1:3] == ["window text 1 1", "= 1"] and empty == "1", log
                    if which == 2: assert lines[0] == "window close" and len(lines) == 3, log
                assert which != 0 or {"poll 0", "poll 1", "poll 2", True, False} <= ways, ways
                print(f"{name}: {CASES} cases identical ({len(seen)} different ways), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
