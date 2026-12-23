"""external_libraries/havok/file_system.cpp (Havok's file system, directory listing, stream reader and writer) against the
original (native replay, replay.py): the same FIOS calls with the same arguments, the same results and the same objects over
random objects, answers and failures; Havok's own string and path helpers run in the image. Then the overrides (P0111) against
the original on real files, each in a folder of its own: random sequences of opens, reads, peeks, writes, seeks, listings and
failures, compared call by call (havok_file_system_probe.cpp).
"""
import ctypes as C
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("00c37560", "file_system_open_reader"), ("00c37590", "file_system_open_writer"), ("00c375d0", "file_system_remove"),
    ("00c375f0", "file_system_make_directory"), ("00c37610", "file_system_stat"), ("00c37690", "file_system_list"),
    ("00c37790", "listing_delete"), ("00c37830", "listing_next"), ("00c379c0", "listing_destroy"), ("00c3e6b0", "writer_open"),
    ("00c3e790", "writer_delete"), ("00c3e800", "writer_destroy"), ("00c3e840", "writer_write"), ("00c3e930", "writer_flush"),
    ("00c3e940", "writer_good"), ("00c3e960", "writer_seek"), ("00c3e980", "stream_tell"), ("00c3e990", "reader_open"),
    ("00c3ea70", "reader_delete"), ("00c3eae0", "reader_destroy"), ("00c3eb20", "reader_read"), ("00c3eb60", "reader_peek"),
    ("00c3ebc0", "reader_seek")]]
CASES, SEQUENCES, STEPS = 4000, 200, 80


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("havok_file_system_probe.cpp", tmp, [
            "external_libraries/havok/file_system.cpp", "../enhanced/external_libraries/havok/file_system.cpp",
            "../native/src/file_device.cpp"], trap_native=True)
        lib.probe_setup.argtypes = [C.c_char_p]
        lib.probe_faithful.argtypes = [C.c_int, C.c_uint64]
        lib.probe_files.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_faithful.restype = lib.probe_files.restype = C.c_uint64
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot):
            lib.probe_setup(str(tmp).encode())
            for which, (_, _, name) in enumerate(FUNCTIONS):
                if bad := lib.probe_faithful(which, CASES):
                    raise AssertionError(f"{name} case {bad - 1}:\n" + lib.probe_report().decode("utf-8", "replace"))
            before, checked = lib.probe_open_files(), C.c_uint64()
            if bad := lib.probe_files(SEQUENCES, STEPS, checked):
                raise AssertionError(f"real files, sequence {bad - 1}:\n" + lib.probe_report().decode("utf-8", "replace"))
            assert lib.probe_open_files() == before, "a file or directory was left open"
            print(f"Havok's files: {len(FUNCTIONS)} functions, {CASES} cases each identical; the overrides the same as the original "
                  f"on real files over {checked.value} calls", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
