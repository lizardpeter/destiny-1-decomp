"""engine/platform/system_dialog.cpp (the console's message window) against the original (native replay, replay.py):
the same calls, dialog parameters and screen states over random answers. The enhanced overrides (P0095) show the
messages in windows of the PC's and never reach the console's.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0079eec0", "message_screen_tick"), ("ps4-0133", "0079ef50", "message_screen_show"),
             ("ps4-0133", "00b40660", "stop_message_show"), ("ps4-0133", "00b40770", "stop_message_closed"),
             ("ps4-0133", "00b40790", "stop_end"), ("ps4-0133", "0005b0e0", "crash_progress")]
CASES = 5000
PATCHED = [0x012aba00, 0x012aba10, 0x012aba20, 0x012aba30, 0x00788e50, 0x00788e30, 0x00788e10, 0x00783ed0, 0x00244ee0,
           0x00245ef0, 0x0079ef50, 0x000be970, 0x0005a6f0, 0x0008b0d0, 0x00069340, 0x0008b890, 0x0008b5f0, 0x0005b310,
           0x00f84810]
PHASES = 0x019048e0
SHOW = 0x0079ef50


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("system_dialog_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/system_dialog.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/system_dialog.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            whole = bytes(mem[SHOW:SHOW + 12])
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            phases = [C.create_string_buffer(n) for n in (b"....", b"Misc", b"Video", b"Dump", b"Compress", b"Upload", b"Done")]
            struct.pack_into("<7Q", mem.view, PHASES, *(C.addressof(n) for n in phases))
            stand_in = bytes(mem[SHOW:SHOW + 12])
            original = (C.c_uint64 * 6)(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                mem[SHOW:SHOW + 12] = whole if which == 1 else stand_in  # (the tick's test has a stand-in for it)
                logs = set()
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    logs.add(lib.probe_log(0))
                seen = set()
                for case in range(CASES):
                    log = lib.probe_enhanced(which, case).decode()
                    lines = log.splitlines()
                    assert "dialog" not in log, (name, case, log)
                    is_open = lib.probe_open()
                    if which == 0 and "window open?" in log:  # one was open: it stays until it is closed
                        assert lines[-1].startswith("screen 2 " if is_open else "screen 1 "), log
                        assert lines[:2] == ["current?", "window open?"] and len(lines) == 3, log
                        seen.add(is_open)
                    if which == 1:
                        assert len(lines) == 2 and lines[0].startswith("window '") and lines[1].startswith("screen 2 "), log
                        assert lib.probe_left() == 1, log
                        seen.add(lines[0])
                    if which == 2:
                        assert lines[0] == "stop window 'why it stopped'" and len(lines) == 2, log
                    if which == 3:
                        assert lines[:2] == ["window open?", f"= {1 - is_open}"], log
                        seen.add(is_open)
                    if which == 4:
                        assert lines[0] == "stop for 1" and "trap" not in log, log
                    if which == 5:  # logged, and in the file if one is open; nothing drawn, no GPU call
                        assert lines[0] == "log 5" and lines[1].startswith("crash: ["), log
                        assert lines[1].endswith(("% ", "% writing")), log
                        assert "draw" not in log and "submit" not in log, log
                        assert log.count(lines[1][len("crash: "):]) == 1 + ("file flush 1" in log), log
                        seen.add("file flush 1" in log)
                assert which in (2, 4) or len(seen) == 2, (name, seen)
                print(f"{name}: {CASES} cases identical ({len(logs)} different), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
