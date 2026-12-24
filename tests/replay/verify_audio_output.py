"""external_libraries/wwise/audio_output.cpp (Wwise's lower engine start 00f034a0 and stop 00f034e0, its sinks
00f036f0 / 00f03960 / 00f03af0 and the audio frame 00f03550) against the original (native replay, replay.py).

libSceAudioOut, the memory pool, the mixer and the engine calls around them are patched to the probe's stand-ins.
The original and the reconstruction must make the same calls with the same arguments and leave the same sinks,
settings and memory. The enhanced overrides (P0085) write to the probe's PC audio output and are checked by
meaning: the same streams open and close, the same samples reach them, the lock is let go for the wait.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("00f034a0", "sound_engine_start"), ("00f034e0", "sound_engine_stop"), ("00f036f0", "sink_create"),
    ("00f03960", "sink_open"), ("00f03af0", "sink_close"), ("00f03550", "audio_frame")]]
CASES = 3000
GUARD = 0x01a1f100
# sceAudioOutInit, Open, SetVolume, Output, Outputs, Close; memset; scePthreadMutexLock, Unlock (stubs); the pool's
# allocate and free, codec registration, 00ef5630, 00ef5700, the decoder's 00f1bdb0, 00f1bde0, 00f1beb0, the
# capture's end, the mixer (entries)
PATCHED = [0x012abfc0, 0x012abfd0, 0x012abfe0, 0x012abff0, 0x012abfb0, 0x012ac000, 0x012aa980, 0x012ab110,
           0x012ab120, 0x00e965e0, 0x00e96720, 0x00eb9420, 0x00ef5630, 0x00ef5700, 0x00f1bdb0, 0x00f1bde0,
           0x00f1beb0, 0x00f0c8f0, 0x00ef8c00]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("audio_output_probe.cpp", tmp, [
            "external_libraries/wwise/audio_output.cpp",
            "../enhanced/external_libraries/wwise/audio_output.cpp",
            "../enhanced/external_libraries/wwise/frame_size.cpp"], trap_native=True)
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
                bad = lib.probe_run(which, 70 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"Wwise output: {len(FUNCTIONS)} functions, {checked[0]} cases faithful identical, "
                  f"{checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
