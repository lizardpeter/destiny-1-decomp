"""What verify_render_view.py and verify_shader_constants.py share: their probe, and the originals' callees."""
import ctypes as C
import struct

import replay

GFX = "evil/shared/engine/source/engine/gfx/"
SOURCES = [GFX + "render_view.cpp", GFX + "shader_constants.cpp", "../enhanced/" + GFX + "render_view.cpp",
           "../enhanced/" + GFX + "shader_constants.cpp", "../enhanced/" + GFX + "late_latch.cpp",
           "evil/shared/engine/source/omaha/player_control/view_facing.cpp",
           "../enhanced/evil/shared/engine/source/omaha/player_control/view_facing.cpp"]
# in the probe's order; then memcpy (its import stub) and the stack guard
CALLEES = [0x812e70, 0x813320, 0x817980, 0x835420, 0x8378b0, 0x7e2c90, 0x7df630, 0x82be10, 0x829300, 0x12aa7c0]
GUARD = 0x1a1f100


def load(tmp):
    lib = replay.build("render_view_probe.cpp", tmp, SOURCES, trap_native=True)
    u64 = C.c_uint64
    lib.probe_fn.restype = lib.probe_views.restype = lib.probe_stages.restype = lib.probe_latch.restype = u64
    lib.probe_views.argtypes = [u64] * 4
    lib.probe_stages.argtypes = [u64] * 3
    lib.probe_latch.argtypes = [u64, u64, C.POINTER(C.c_double)]
    lib.probe_report.restype = C.c_char_p
    return lib


def hook(mem, lib, keep=()):
    for i, va in enumerate(CALLEES):
        if va not in keep:
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
    struct.pack_into("<Q", mem.view, GUARD, lib.probe_fn(len(CALLEES)))


def check(lib, bad, what):
    if bad:
        raise AssertionError(f"{what} case {bad - 1}: " + lib.probe_report().decode())
