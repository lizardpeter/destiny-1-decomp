"""engine/platform/trophies.cpp (the engine's trophy jobs on the console's trophy library) against the original (native
replay, replay.py): the same calls, globals and jobs over random answers. The enhanced overrides (P0097) keep the
trophies on the PC and never reach the console's library.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002f1fe0", "trophies_init"), ("ps4-0133", "002f2160", "trophies_shutdown"),
             ("ps4-0133", "002f2860", "trophies_register"), ("ps4-0133", "002f2920", "trophies_report"),
             ("ps4-0133", "002f28a0", "trophies_earned"), ("ps4-0133", "002f29a0", "trophy_unlock")]
CASES = 5000
PATCHED = [0x000af600, 0x0023a430, 0x0023a4a0, 0x000af8f0, 0x012aac40, 0x012ab910, 0x012ab920, 0x012ab930, 0x012ab940,
           0x012ab950, 0x012ab970, 0x012ab960, 0x012ab980]
CONSOLE = ("user", "create", "handle", "context", "register", "info", "state", "unlock")


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("trophies_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/trophies.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/trophies.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_word.restype = C.c_uint32
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * 6)(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                known = set()
                for case in range(CASES):
                    log = lib.probe_enhanced(which, case).decode()
                    lines = log.splitlines()
                    assert not any(line.startswith(CONSOLE) for line in lines), (name, case, log)
                    given = lines[-1] == "given 1"
                    if which == 0:  # everything but the console's part, which the faithful one adds
                        theirs = [x for x in (lib.probe_faithful(original, 0, case), lib.probe_log(0))[1].decode().splitlines()
                                  if not x.startswith(CONSOLE)]
                        assert lines[:5] == theirs[:5] and lines[-2].endswith("globals 1"), (log, theirs)
                    if which == 1: assert [x.split()[-1] for x in lines[:4]] == ["a8", "70", "38", "18"] and lines[-2].endswith("globals 0"), log
                    if which in (2, 3): assert lines[0] == f"= 1 {0 if given else 0x1234:x}", log
                    if which == 2: assert lib.probe_word(6) == 0, log
                    if which == 4:
                        assert lines[:2] == ["PC earned 18", f"= 1 {0 if given else 0x1234:x}"], log
                        assert [lib.probe_word(6 + i) for i in range(4)] == [0x10, 0x11, 0x12, 0x13], log
                    if which == 5:
                        ok = lines[1].startswith("= 1")
                        known.add(ok)
                        assert lines[0] == "PC unlock 1 24" and lines[1].split()[2] == (("0" if ok else "ffffffff") if given else "1234"), log
                assert which != 5 or len(known) == 2
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
