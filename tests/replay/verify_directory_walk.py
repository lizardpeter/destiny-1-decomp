"""engine/io/directory_walk.cpp (the directory walker 0008d4b0 / 0008d680 / 0008d710 and the storage-root
helpers 000870a0..000877d0) against the original (native replay, replay.py).

The kernel's calls, libc's memset / strncpy / strcmp and the engine helpers these functions call (its path
object's functions, path translation, allocator, logging, info) are patched to the probe's stand-ins over a
directory tree modelled in the probe. The original and the reconstruction must make the same calls with the
same arguments and leave the same walk state, entries found, folders made and storage root. The enhanced
overrides (P0080) are checked against the original by meaning: the same entries in the same order, the same
path objects, the walk's path, pattern, depth and open levels, the same folders and roots (the console's
retail answer: a game folder not writable by everyone, no host share).
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("0008d4b0", "directory_walk_open"), ("0008d680", "directory_walk_close"), ("0008d710", "directory_walk_next"),
    ("000870a0", "storage_root"), ("00087230", "storage_make_datamine"), ("00087380", "storage_make_core_saves"),
    ("000874e0", "storage_make_temp_folder"), ("00087660", "storage_check_test_data"),
    ("000877d0", "host_share_present")]]
CASES = 2000
GUARD = 0x01a1f100
# sceKernelOpen, Close, Getdents, Stat, Fstat, Mkdir (stubs); the path object's copy, push, pop, append,
# translation, part checks (00087e50, 00088af0, 00087b10, 00087e30), info (0008b7a0), the allocator
# (000b4d00 / 000b4d40), logging and file objects (00087ad0, 0008a8c0, 0008aa70 behind the thunk 0008aa60,
# 0008ab90) (entries);
# libc's memset, strncpy, strcmp (stubs)
PATCHED = [0x012aad70, 0x012aad90, 0x012aaf30, 0x012aadb0, 0x012aad80, 0x012aada0,
           0x00087ed0, 0x00087fb0, 0x00088120, 0x00088400, 0x000886e0, 0x00087e50, 0x00088af0, 0x00087b10,
           0x00087e30, 0x0008b7a0, 0x000b4d00, 0x000b4d40, 0x00087ad0, 0x0008a8c0, 0x0008aa70, 0x0008ab90,
           0x012aa980, 0x012aabc0, 0x012aa800]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("directory_walk_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/io/directory_walk.cpp",
            "../enhanced/evil/shared/engine/source/engine/io/directory_walk.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_fn.argtypes = [C.c_int]
        lib.probe_set_original.argtypes = [C.c_int, C.c_uint64]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_int, C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            checked = (C.c_uint64 * 2)()
            for which, (_, va, name) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                bad = lib.probe_run(which, 80 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"directory walker and storage roots: {len(FUNCTIONS)} functions, {checked[0]} cases faithful "
                  f"identical, {checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
