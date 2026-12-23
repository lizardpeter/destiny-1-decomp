"""engine/platform/downloadable_content.cpp (add-ons and the streaming install, on the console's libSceAppContent and
libScePlayGo) against the original (native replay, replay.py): the same calls, arguments and state over random
containers, pools, handles, answers and failures. The enhanced overrides (P0104) never ask the console: everything is
installed, no store has add-ons, downloads are folders of the PC's.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "000bac40", "streaming_install_init"), ("ps4-0133", "000bacc0", "streaming_install_shutdown"),
             ("ps4-0133", "000bad30", "streaming_install_check"), ("ps4-0133", "001e58e0", "install_progress_make"),
             ("ps4-0133", "000bb950", "marketplace_content_list"), ("ps4-0133", "000bbc10", "entitlements_list"),
             ("ps4-0133", "000bb060", "content_unmount"), ("ps4-0133", "000bb170", "content_empty_when_idle"),
             ("ps4-0133", "000bc4d0", "content_mount_run"), ("ps4-0133", "000bc640", "content_remove_run"),
             ("ps4-0133", "0008a470", "download_space"), ("ps4-0133", "00296990", "sku_is_trial")]
CASES = 4000
PATCHED = [0x000af600, 0x000af8f0, 0x00064e90, 0x000ba9f0, 0x000baa20, 0x0006e0d0, 0x00087ad0, 0x00087af0,
           0x000ba150, 0x000ba9c0, 0x0008abb0, 0x0008b480, 0x000ba970, 0x00065030, 0x000886e0,
           0x012ab160, 0x012ab170, 0x012ab180, 0x012ab190, 0x012ab1a0, 0x012ab1b0, 0x012ab490, 0x012ab4a0,
           0x012ab1c0, 0x012ab1e0, 0x012ab1d0, 0x012aad70, 0x012aad90, 0x012aada0, 0x012aae40, 0x012ab770, 0x000b7c40]
PROGRESS_REFRESH = 0x01907dc0 + 0x48
LANGUAGES = 0x019058d0
LANGUAGE_NAMES = [0x1613e8c, 0x1613e8f, 0x1613e93, 0x1613e96, 0x1613e99, 0x1613e9c, 0x1613e9f, 0x1613ea2, 0x1613ea6,
                  0x1613eaa, 0x1613eae, 0x1613eb1]


def check_enhanced(lib, name, which, case, seen):
    """After probe_faithful of the same case: what the override did, by meaning."""
    theirs = lib.probe_log(1).decode().splitlines()
    as_theirs, untouched = (lambda s: (s & 1, s & 2))(lib.probe_enhanced(which, case))
    log = lib.probe_log(0).decode()
    lines = log.splitlines()
    assert not any(line.startswith("sce") for line in lines), (name, case, log)
    what = (name, case, lines, theirs)
    left = [lib.probe_left(i) for i in range(6)]
    if which == 0: assert len(lines) == 1 and left[1:] == [0, 1, 0xffff, 1, 0], (what, left)
    if which == 1: assert len(lines) == 1 and untouched, what
    if which == 2: assert len(lines) == 1 and left[1] == 0, what
    if which == 3: assert lines == ["= -2 1234"] and untouched, what
    if which in (4, 5):
        assert lines == [f"= {int(left[0] in (0, 3))} 1234"] and untouched, (what, left)
        if theirs[-1] == "= 1 1234" or left[0] not in (0, 3): assert lines[-1] == theirs[-1], what
        seen.add(lines[0])
    if which in (6, 7, 9):  # the engine's own part, whole
        assert [x for x in lines if not x.startswith("PC")] == [x for x in theirs if not x.startswith("sce")] and as_theirs, what
        wiped = "sce format '/download0'" in theirs
        assert ("PC folder '/download0' 1" in lines) == wiped and log.count("PC ") == wiped, what
        seen.add((wiped, untouched != 0, len(lines) > 2))
    if which == 8:
        assert untouched, what
        if lib.probe_task_kind(8) == 2: assert lines == ["= 1 1234"], what
        else: assert lines[0] == theirs[0] and lines[1] == "PC folder " + theirs[1].split()[3] + " 0" and len(lines) == 3, what
    if which == 10: assert lines == ["PC space", f"= 1 {0x123456789 << 10:x}"], what
    if which == 11: assert lines == ["= 0 1234"], what


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("downloadable_content_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/downloadable_content.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/downloadable_content.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_walk.argtypes = [C.POINTER(C.c_uint64), C.c_uint64, C.c_int]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_log.restype = C.c_char_p
        lib.probe_init()
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            struct.pack_into("<Q", mem.view, PROGRESS_REFRESH, lib.probe_fn(len(PATCHED)))
            for i, at in enumerate(LANGUAGE_NAMES): struct.pack_into("<Q", mem.view, LANGUAGES + 16 * i, mem.addr + at)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * len(FUNCTIONS))(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            walk = (C.c_uint64 * 2)(mem.addr + 0x000b9790, mem.addr + 0x000b98e0)
            for case in range(CASES):
                for kind in range(5): assert lib.probe_walk(walk, case, kind) == 0, (case, kind)
            for which, (_, _, name) in enumerate(FUNCTIONS):
                logs, seen = set(), set()
                for case in range(CASES):
                    if differs := lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, differs, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    logs.add(lib.probe_log(0))
                    check_enhanced(lib, name, which, case, seen)
                if which in (4, 5): assert len(seen) == 2, seen
                if which == 7: assert len({s[0] for s in seen}) == 2 and any(not s[2] for s in seen), seen
                print(f"{name}: {CASES} cases identical ({len(logs)} different), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
