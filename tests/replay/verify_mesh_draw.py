"""engine/gfx/mesh_draw.cpp (mesh_draw, 00845f10) against the original (native replay, replay.py), and its enhanced
override (P0148, P0158).

Random meshes: up to three sets of parts, up to 300 parts of up to 200 instances each, flags of every kind, materials
and buffers shared by some parts, objects with and without a vertex stream of their own, every pass. In the first pass all it calls are
recorders. The original and both of ours must make the same calls with the same arguments in the same order, with the
same matrix in place at each; the enhanced one writes an instance's matrix itself, where the original calls 0081fe10.
A second pass compares the traces from the original and enhanced filter pair on the same meshes.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00845f10", "mesh_draw")]
GFX = "evil/shared/engine/source/engine/gfx/"
CALLEES = [0x82b940, 0x82b900, 0x12aa7c0, 0x844d00, 0x844e40, 0x82e420, 0x7deb70, 0x82b850, 0x82b8a0, 0x7dee30, 0x7dec20, 0x7e0f70,
           0x7e10e0, 0x82cb90, 0x81fe10, 0x7e15d0, 0x7de460, 0x82b930, 0x82ba20]
GUARD = 0x1a1f100
CASES = 20000


def install_recorders(lib, mem):
    lib.probe_fn.restype = C.c_uint64
    for i, va in enumerate(CALLEES):
        mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
    struct.pack_into("<Q", mem.view, GUARD, lib.probe_fn(len(CALLEES)))


def integrated(lib, mem, originals):
    """Compare both filters as a pair inside mesh_draw, with identical draw traces."""
    lib.probe_override.restype = C.c_uint64
    lib.probe_override.argtypes = [C.c_uint64]
    lib.probe_filter_phase.argtypes = [C.c_int]
    lib.probe_filter_phase.restype = None
    overrides = {}
    for va in originals:
        address = lib.probe_override(va)
        if not address:
            raise AssertionError(f"missing enhanced filter {va:x}")
        overrides[va] = b"\x48\xb8" + struct.pack("<Q", address) + b"\xff\xe0"
    draws = C.c_uint64()
    for batch in range(32):
        for phase, entries in enumerate((originals, overrides), 1):
            for va, entry in entries.items():
                mem[va:va + len(entry)] = entry
            lib.probe_filter_phase(phase)
            bad = lib.probe_run(mem.addr + 0x845f10, 101 + batch, 64, C.byref(draws))
            if bad:
                raise AssertionError(f"filter batch {batch} case {bad - 1}: " + lib.probe_report().decode(errors="replace"))
    lib.probe_filter_phase(0)
    if not draws.value:
        raise AssertionError("integrated test produced no draws")
    print(f"2048 meshes with original and enhanced filters matched ({draws.value // 2} draws)", flush=True)


def main(eboot, dx12=False):
    with replay.tempdir() as tmp:
        sources = [prefix + GFX + name for prefix in ("", "../enhanced/") for name in ("mesh_draw.cpp", "mesh_visibility.cpp")]
        lib = replay.build("mesh_draw_probe.cpp", tmp, sources, trap_native=True, cxxflags=("-DD1_DX12",) if dx12 else ())
        u64 = C.c_uint64
        lib.probe_run.restype = u64
        lib.probe_run.argtypes = [u64, u64, u64, C.POINTER(u64)]
        lib.probe_report.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            originals = {va: bytes(mem[va:va + 12]) for va in (0x844d00, 0x844e40)}
            install_recorders(lib, mem)
            draws = u64()
            bad = lib.probe_run(mem.addr + 0x845f10, 13, CASES, C.byref(draws))
            if bad:
                raise AssertionError(f"mesh_draw case {bad - 1}: " + lib.probe_report().decode(errors="replace"))
            label = "DX12 material-aware comparison" if dx12 else "faithful and enhanced"
            print(f"mesh_draw: {CASES} meshes matched, {label} ({draws.value} draws)", flush=True)
            joined = C.c_uint32()
            calls = lib.probe_together(C.byref(joined))
            if not calls:
                raise AssertionError("no draws were handed over together")
            print(f"{joined.value} of the enhanced one's draws handed over in {calls} calls", flush=True)
            integrated(lib, mem, originals)
            if dx12:
                count = lib.probe_patch_draws()
                if count <= 0:
                    raise AssertionError("no DX12 patch draws")
                print(f"DX12 patch calls validated: {count}, stale reference topologies corrected: {lib.probe_stale_topologies()}")


if __name__ == "__main__":
    main(sys.argv[1], "--dx12" in sys.argv[2:])
