"""engine/platform/system_service.cpp (the engine's questions to the console's system software) against the original
(native replay, replay.py): the same calls, arguments and globals over random answers, failures and events. The
enhanced overrides (P0095) ask the PC instead and never the console, and still tell the network events' listeners.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00002280", "system_services_init"), ("ps4-0133", "000022c0", "system_modules_unload"),
             ("ps4-0133", "00067490", "application_state_tick"), ("ps4-0133", "000687d0", "user_name"),
             ("ps4-0133", "00291870", "language_init"), ("ps4-0133", "00295460", "network_events_tick")]
CASES = 5000
PATCHED = [0x012aa840, 0x012aa850, 0x012aa860, 0x012aa870, 0x012aabf0, 0x012aac00, 0x00067090, 0x00067550, 0x000694d0,
           0x000014d0, 0x012aac40, 0x012aac50, 0x012aac60, 0x00065030, 0x012ab6b0, 0x012ab6f0, 0x012ab700, 0x002e82f0,
           0x002949c0, 0x002449b0, 0x002449c0, 0x00294a00]
MEMCPY = 0x012aa7c0
CONSOLE = ("common init", "suspend notification", "loaded?", "unload", "ready for", "initial user", "user init",
           "user name", "param", "receive", "state ")


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("system_service_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/system_service.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/system_service.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64, C.c_int]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        memcpy = C.cast(C.CDLL(None).memcpy, C.c_void_p).value
        with replay.map_image(eboot) as mem:
            for va, fn in [*((va, lib.probe_fn(i)) for i, va in enumerate(PATCHED)), (MEMCPY, memcpy)]:
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * 6)(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                logs = set()
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    logs.add(lib.probe_log(0))
                told = 0
                for case in range(CASES):
                    invited = which == 5 and case % 2
                    log = lib.probe_enhanced(which, case, invited).decode()
                    asked = [x for x in log.splitlines() if x == "status" or x.startswith(CONSOLE)]
                    assert not asked and "WRONG" not in log, (name, case, asked, log)
                    if which == 0: assert log.startswith("= 1\n"), log
                    if which == 2: assert log.startswith("app tick\n") and log.count("\n") == 2, log
                    if which == 3:  # the name is copied unless the game is quitting
                        assert "\n= 1\n" in log and "unknown_user" not in log, log
                        assert log.startswith("not quitting\ncopy 'name" if "copy" in log else "quitting\n"), log
                    if which == 3 and "copy" not in log: told += 1
                    if which == 4: assert log.startswith("PC language\n") and " language 6 " in log, log
                    if which == 5:
                        assert log.startswith("np\ntake 140\n"), log
                        if invited: assert "tell 24\n" in log, log
                        told += "tell 24\n" in log
                if which in (3, 5): assert 0 < told < CASES, told
                print(f"{name}: {CASES} cases identical ({len(logs)} different), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
