"""external_libraries/wwise/timing.cpp (where Wwise reads the clock: the positions of music 00e9a3a0 / 00e9a570 and of
sounds 00ee0f90 / 00ee11d0, the audio frame's mix 00ef8cd0, the stream manager's scheduler 00f20f30 / 00f21280 and
transfers 00f221a0; the interactive music's start, stop and end 00e981a0 / 00e985d0 / 00e99100; the threaded bank
manager's 00eba830 / 00ef2c50) against the original (native replay, replay.py).

The clock, locks, events and the engine's functions around them are patched to the probe's stand-ins. The original and
the reconstruction must make the same calls and leave the same memory; the enhanced overrides (P0116) too, with the
PC's clock, locks and events in their place.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("00e9a3a0", "music_position_add"), ("00e9a570", "music_position_set"), ("00ee0f90", "source_position_set"),
    ("00ee11d0", "source_position_get"), ("00ef8cd0", "mix_frame"), ("00f20f30", "stream_device_starts"),
    ("00f21280", "stream_schedule"), ("00f221a0", "stream_transfer"), ("00e981a0", "music_start"),
    ("00e985d0", "music_stop"), ("00e99100", "music_context_remove"), ("00eba830", "bank_thread_done"),
    ("00ef2c50", "bank_manager_with_thread_create")]]
CASES = 4000
GUARD = 0x01a1f100
PATCHED = [0x012abf20, 0x012ab110, 0x012ab120, 0x012ab350, 0x012ab360, 0x012ab370, 0x012ab380, 0x00e965e0, 0x00e96720,
           0x00ecef60, 0x00ef7bc0, 0x00efcb80, 0x00ef8440, 0x00eff200, 0x00efdaf0, 0x00ef7b20, 0x00ecf170, 0x00ecf360,
           0x00ef5820, 0x00efad00, 0x00ed06f0, 0x00ef92d0, 0x00f21000, 0x00f21550, 0x00f28090, 0x00f280d0, 0x00f27d30,
           0x00f28220, 0x00e97d30, 0x00ebadd0, 0x00ebae20, 0x00ebae30, 0x00ebaeb0, 0x00eb9400, 0x00e9a0a0, 0x00e9a360,
           0x01215370, 0x00e9a680, 0x00ee08c0, 0x00e9b710, 0x00ec1410, 0x00f0bd10, 0x012ab2c0, 0x012ab2d0, 0x012ab2e0,
           0x012ab130]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("wwise_timing_probe.cpp", tmp, [
            "external_libraries/wwise/timing.cpp",
            "../enhanced/external_libraries/wwise/timing.cpp"], trap_native=True)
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
            for which, (_, va, _name) in enumerate(FUNCTIONS):
                lib.probe_set_original(which, mem.addr + int(va, 16))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                bad = lib.probe_run(which, 130 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"Wwise timing: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
