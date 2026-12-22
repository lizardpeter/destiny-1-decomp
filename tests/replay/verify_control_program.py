"""omaha/player_control/control_program.cpp (control_program_run, 00744990) against the original (native replay,
replay.py), and its enhanced override (P0082).

Every callee is patched to a recorder in the probe; the control programs, the tag and object tables, the
players' block, the control records and the input state are the probe's. The original and the reconstruction
must make the same calls with the same arguments and leave the same event, program slots, program data, records
and input state. The enhanced function must do the same while no weapon is asked for; with one asked for (an
index, or a step forward or back) the wanted weapon and the event's weapon are that one, when the unit has it and
the program took the input, and the rest of the event is unchanged.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00744990", "control_program_run")]
CASES = 6000
GUARD = 0x01a1f100
PATCHED = [0x923110, 0x914540, 0x928560, 0x10c430, 0x8e3b10, 0x1dad30, 0x0014d0, 0x958d30, 0x9230f0, 0x9231e0,
           0x959fc0, 0x744850, 0x73d590, 0x91ab30, 0x62a590, 0xbd5bf0, 0xbd5b80, 0xbd1c50, 0xbd51e0, 0x354cf0,
           0x3554c0, 0x928520, 0xbcf4a0, 0xbd3540, 0xbd1b80, 0xbc9790, 0x91b500, 0x8e3ae0, 0x920b90, 0x526f80,
           0x353510, 0x12aa7c0, 0x072050, 0x5c4590, 0xbd5340, 0xbd7310, 0x9828d0, 0x3f6ff0, 0x3f7050, 0x913f50]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("control_program_probe.cpp", tmp, [
            "evil/shared/engine/source/omaha/player_control/control_program.cpp",
            "../enhanced/evil/shared/engine/source/omaha/player_control/control_program.cpp",
            "../enhanced/evil/shared/engine/source/omaha/player_control/view_facing.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_set_original.argtypes = [C.c_uint64]
        lib.probe_run.restype = C.c_uint64
        lib.probe_run.argtypes = [C.c_uint64, C.c_uint64, C.POINTER(C.c_uint64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, GUARD, C.addressof(guard))
            lib.probe_set_original(mem.addr + 0x744990)
            checked = (C.c_uint64 * 3)()
            bad = lib.probe_run(7, CASES, checked)
            if bad:
                raise AssertionError(f"control_program_run case {bad - 1}: " + lib.probe_report().decode())
            print(f"control_program_run: {checked[0]} cases faithful identical; enhanced {checked[1]} identical with no "
                  f"weapon asked for, {checked[2]} with one", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
