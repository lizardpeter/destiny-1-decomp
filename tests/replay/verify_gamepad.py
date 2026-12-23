"""engine/input/gamepad.cpp (the gamepad module 000ada40 / 000adbd0 / 000adc00 / 000ae0c0 / 000ae260 /
000ae390 and the boot-time button check 0008a040) against the original (native replay, replay.py).

libScePad's calls, the user service, the app-content calls and the engine helpers these functions call
(thread_sleep_ms, temp_storage_mount, str_copy) are patched to the probe's stand-ins over a modelled
controller. The original and the reconstruction must make the same calls with the same arguments and leave
the same module records and gamepad states. The enhanced overrides (P0081) read the same controller through
the probe's PC controller device and are checked against the original by meaning: the same states (sticks to
the console's byte), connected answers, open slots, rumble and light per slot, and the boot check's mount and
name, without a call to the console's user, module or app-content services (P0104).
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in [
    ("000ada40", "gamepad_open"), ("000adbd0", "gamepad_close"), ("000adc00", "gamepad_state_update"),
    ("000ae0c0", "gamepad_poll"), ("000ae260", "gamepad_vibration"), ("000ae390", "gamepad_light_bar"),
    ("0008a040", "boot_button_check")]]
CASES = 2000
GUARD = 0x01a1f100
# scePadInit, Open, Read, Close, GetControllerInformation, ReadState, SetVibration, SetLightBar;
# sceUserServiceGetInitialUser, Initialize; sceSysmoduleLoadModule; sceAppContentInitialize,
# DownloadDataGetAvailableSpaceKb (stubs); thread_sleep_ms, temp_storage_mount, str_copy (entries)
PATCHED = [0x012aae00, 0x012aae10, 0x012aae20, 0x012aae30, 0x012ab0d0, 0x012ab0e0, 0x012ab0f0, 0x012ab100,
           0x012aac40, 0x012aac50, 0x012aa830, 0x012aadf0, 0x012aae40, 0x000f7690, 0x0008a1a0, 0x00065030]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("gamepad_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/input/gamepad.cpp",
            "../enhanced/evil/shared/engine/source/engine/input/gamepad.cpp"], trap_native=True)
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
                bad = lib.probe_run(which, 90 + which, CASES, checked)
                if bad:
                    raise AssertionError(f"{name} case {bad - 1}: " + lib.probe_report().decode())
            print(f"gamepad module and boot button check: {len(FUNCTIONS)} functions, {checked[0]} cases faithful "
                  f"identical, {checked[1]} enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
