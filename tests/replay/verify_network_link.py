"""engine/platform/network_link.cpp (what the engine asks about the network itself) against the original (native replay,
replay.py): the same questions, answers, log lines and globals over random states. The enhanced overrides (P0107) ask the
PC and never the console.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("00068910", "network_machine_number"), ("002e46d0", "network_address_read"), ("002e82f0", "network_link_state"),
    ("002e8390", "network_signal"), ("002e8400", "network_takes_packets_of"), ("00aeb850", "report_session"),
    ("00c40810", "sound_network_open"), ("00c40830", "sound_network_close"))]
CASES = 4000
PATCHED = [0x012aaf90, 0x012aac70, 0x012ab210, 0x00065030, 0x012ab8f0, 0x012ab900, 0x012aa7d0, 0x012aa7e0, 0x00241890,
           0x00241a20, 0x00059170, 0x000e4a10, 0x01008290, 0x000e4aa0, 0x012abe50, 0x012abe60]
CONSOLE = ("info", "mac", "copy", "sscanf", "pton", "net ", "log")


def check(name, log, theirs, on):
    lines, theirs = log.splitlines(), theirs.splitlines()
    assert not [x for x in lines if x.startswith(CONSOLE)], (name, log)
    end = next(x for x in lines if x.startswith("bytes")).split()
    gave = next(x for x in lines if x.startswith("= "))
    if name == "network_machine_number": assert end[1] == "02d11122334555" and end[4] == "45332211d102,", log
    if name == "network_address_read": assert lines[1:3] == [x for x in theirs if not x.startswith(CONSOLE)][1:3] and lines[3] == theirs[-8], (log, theirs)
    if name == "network_link_state": assert end[1][:2] == f"0{on}" and end[2] == "0,", log
    if name == "network_signal": assert gave == "= 0" and end[-1] == "5555", log
    if name == "network_takes_packets_of": assert gave == "= 1", log
    if name == "report_session":
        reports = [x for x in lines if x.startswith("report")]
        assert reports[0].endswith("'a session' 1") and len(reports) == 1 + on, log
        if on: assert reports[1].endswith("'PC 1020304' 0"), log
        numbers = [x.split()[1] for x in lines if x.startswith("number")]
        assert [x.split()[1] for x in reports] == numbers[:1 + on], log
    if name == "sound_network_open": assert [x for x in lines if x.startswith("guard")][3] == theirs[-4], log


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("network_link_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/network_link.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/network_link.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64, C.c_int]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * len(FUNCTIONS))(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    theirs = lib.probe_log(1).decode()
                    check(name, lib.probe_enhanced(which, case, case & 1).decode(), theirs, case & 1)
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
