"""engine/io/file_stream.cpp (the engine's descriptor file API 0008c900..0008d140) against the original (native
replay, replay.py).

The kernel's file-call stubs, errno (libc's __error stub) and the engine helpers these functions call (path
translation, logging, strlen) are patched to the probe's stand-ins, which act on a file system modelled in the
probe, failing at random from the case's seed. The original and the reconstruction must make the same calls
with the same arguments and leave the same files, descriptors, buffers, errno and result. The enhanced
overrides (P0079) are checked against the original by meaning: the same file system, buffers and results, the
same file operations on the PC file device, errno the FreeBSD number of the kernel status the console stored.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("0008c900", "fs_open"), ("0008c9b0", "fs_open_native"), ("0008ca60", "fs_close"), ("0008ca70", "fs_read"),
    ("0008cab0", "fs_write"), ("0008caf0", "fs_gets"), ("0008cc40", "fs_puts"), ("0008cc90", "fs_unlink"),
    ("0008ccf0", "fs_truncate"), ("0008cd50", "fs_rename"), ("0008cdd0", "fs_sync"), ("0008cdf0", "fs_at_end"),
    ("0008ce80", "fs_seek"), ("0008cea0", "fs_tell"), ("0008ced0", "fs_exists"), ("0008cf30", "fs_mkdir"),
    ("0008cf90", "fs_rmdir"), ("0008d000", "fs_size"), ("0008d080", "fs_modified_us"), ("0008d140", "fs_copy")]]
CASES = 2000
GUARD = 0x01a1f100
# sceKernelOpen, Close, Read, Write, Lseek, Stat, Unlink, Truncate, Rename, Fsync, Mkdir, Rmdir, libc's __error
# (their stubs); 000886e0 path translation, 00087ad0 / 00087d20 logging, 000652b0 strlen (their entries)
PATCHED = [0x012aad70, 0x012aad90, 0x012aaea0, 0x012aaec0, 0x012aaed0, 0x012aadb0, 0x012aaee0, 0x012aaef0,
           0x012aaf00, 0x012aaf10, 0x012aada0, 0x012aaf20, 0x012aaeb0, 0x000886e0, 0x00087ad0, 0x00087d20,
           0x000652b0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("file_stream_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/io/file_stream.cpp",
            "../enhanced/evil/shared/engine/source/engine/io/file_stream.cpp"], trap_native=True)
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
                bad = lib.probe_run(which, 78 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"descriptor file API: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
