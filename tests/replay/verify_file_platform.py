"""engine/io/file_platform.cpp and file_requests.cpp (the platform file layer 000802e0..00080a30, the generic
layer's request read / write / delete 0007ee40, 0007f280, 0007f3e0, the temporary-storage mount 0008a1a0)
against the original (native replay, replay.py).

FIOS's and sceAppContent's import stubs, and the engine helpers these functions call, are patched to the
probe's stand-ins (answers from the case's seed, every call logged); the requests, file objects and read
buffers are modelled in the probe. The original and the reconstruction must make the same calls with the same
arguments, return the same and leave the model the same. The enhanced overrides (P0077) are checked against
the original by meaning: the same file calls on the PC file device (open options, handles, offsets, counts,
completions through the device's callback) and every status meaning the same engine error.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("000802e0", "file_operation_done"), ("000803a0", "file_platform_init"), ("000804c0", "file_platform_shutdown"),
    ("000804e0", "file_open_mode"), ("00080570", "file_read_short"), ("000805a0", "file_open"),
    ("00080610", "file_close"), ("00080640", "file_delete"), ("00080670", "file_read"), ("00080740", "file_write"),
    ("000807f0", "directory_delete"), ("00080820", "file_error"), ("00080950", "file_handle_valid"),
    ("00080960", "file_device_wait"), ("00080970", "file_operation_prepare"), ("000809f0", "file_size"),
    ("00080a20", "file_operation_result"), ("00080a30", "file_operation_ok"), ("0007ee40", "file_request_read"),
    ("0007f280", "file_request_write"), ("0007f3e0", "file_request_delete"), ("0008a1a0", "temp_storage_mount")]]
CASES = 2000
GUARD = 0x01a1f100
# FIOS: OpGetActualCount, OpDelete, Initialize, Terminate, FHOpenSync, FHCloseSync, DeleteSync, FHPread, FHPwrite,
# DirectoryDeleteSync, FHGetSize, FHWriteSync; sceAppContent: TemporaryDataUnmount, TemporaryDataMount2,
# TemporaryDataGetAvailableSpaceKb (their stubs); then the engine helpers (their entries): 00082a70 wake,
# 0007e090 finish, 00077010 buffer allocation, 00084130, 00001f70, 000f57e0 wait, 0007cbf0, 000830c0 path,
# 000f2e30 / 000f2e70 lock, 010080a0 sprintf, 000652b0 strlen, 0005c750 log; libc's memcpy (its stub)
PATCHED = [0x012aacc0, 0x012aacd0, 0x012aace0, 0x012aacf0, 0x012aad00, 0x012aad10, 0x012aad20, 0x012aad30,
           0x012aad40, 0x012aad50, 0x012aad60, 0x012aae70, 0x012aae50, 0x012aae60, 0x012aae80,
           0x00082a70, 0x0007e090, 0x00077010, 0x00084130, 0x00001f70, 0x000f57e0, 0x0007cbf0, 0x000830c0,
           0x000f2e30, 0x000f2e70, 0x010080a0, 0x000652b0, 0x0005c750, 0x012aa7c0]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("file_platform_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/io/file_platform.cpp",
            "evil/shared/engine/source/engine/io/file_requests.cpp",
            "../enhanced/evil/shared/engine/source/engine/io/file_platform.cpp"], trap_native=True)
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
                bad = lib.probe_run(which, 77 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"platform file layer: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
