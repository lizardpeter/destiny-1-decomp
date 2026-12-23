"""Oodle's file functions (external_libraries/oodle/platform_files.cpp, 01274d20..012756d0) against the original (native
replay, replay.py).

The console's import stubs and the library's memory functions are patched to the probe's stand-ins, which log every call;
which calls fail, and at what, is the case's choice. The reconstruction must make the same calls with the same arguments,
return the same and leave the same file, information, text, last error and memory. The overrides (P0113) must ask the PC
file device for what the original's calls mean, and give the same answers, with each error by the condition it stands for.
Three things are the PC's own: the reason an open failed is kept (B0238), a directory is listed whole (B0239), and errors
have the PC's words.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("01274d20", "file_error_kind"), ("012756d0", "file_error_text"), ("01274dd0", "file_open"), ("01274e70", "file_close"),
    ("01274ef0", "file_resize"), ("01274f40", "file_info"), ("01275020", "file_info_of"), ("01275100", "file_set_info"),
    ("012751a0", "file_read"), ("012751f0", "file_write"), ("01275250", "file_make_writable"), ("01275290", "file_delete"),
    ("012752d0", "file_rename"), ("01275340", "directory_open"), ("012754a0", "directory_next"),
    ("01275490", "directory_close"), ("01275680", "directory_make")]]
CASES = 5000
# in the probe's order: open, fsync, ftruncate, close, fstat, stat, pread, pwrite, chmod, utimes, unlink, rename, mkdir,
# getdents; the library's allocate and its two frees; strcmp, strcpy, strcat
STUBS = [0x012aad70, 0x012aaf10, 0x012ac450, 0x012aad90, 0x012aad80, 0x012aadb0, 0x012ac480, 0x012ac490, 0x012ac460,
         0x012ac470, 0x012aaee0, 0x012aaf00, 0x012aada0, 0x012aaf30, 0x01278690, 0x012787b0, 0x012787f0, 0x012aa800,
         0x012abd90, 0x012abef0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("oodle_files_probe.cpp", tmp, ["external_libraries/oodle/platform_files.cpp",
                                                          "../enhanced/external_libraries/oodle/platform_files.cpp"])
        lib.probe_fn.restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_set_original.argtypes = [C.c_int, C.c_uint64]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, stub in enumerate(STUBS):
                mem[stub:stub + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            lib.probe_start()
            for which, (_, va, _) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
            checked = (C.c_uint64 * 2)()
            for which, (_, va, name) in enumerate(FUNCTIONS):
                bad = lib.probe_run(which, 97 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"Oodle's files: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
