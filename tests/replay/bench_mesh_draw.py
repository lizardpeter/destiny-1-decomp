"""Run with python tests/replay/bench_mesh_draw.py EBOOT BASELINE_REV [visibility|occlusion].

Measure the complete enhanced mesh_draw against a previous enhanced revision on identical warm meshes.
The device recorders return immediately. These are CPU call costs, not in-game timings.
"""
import ctypes as C
from pathlib import Path
from statistics import median
import struct
import subprocess
import sys

import replay
from verify_mesh_draw import GFX, install_recorders


def main(eboot, baseline, mode="none"):
    filter_id = ("none", "visibility", "occlusion").index(mode)
    with replay.tempdir() as tmp:
        path = GFX + "mesh_draw.cpp"
        previous = Path(tmp) / "previous.cpp"
        source = subprocess.check_output(["git", "show", f"{baseline}:enhanced/{path}"], cwd=replay.ROOT)
        previous.write_bytes(b"#define mesh_draw_enhanced mesh_draw_before\n" + source)
        sources = [path, previous, "../enhanced/" + path]
        if filter_id:
            sources += [prefix + GFX + "mesh_visibility.cpp" for prefix in ("", "../enhanced/")]
        lib = replay.build("mesh_draw_bench.cpp", tmp, sources, trap_native=True)
        lib.time_meshes.argtypes = [C.c_uint] * 4 + [C.POINTER(C.c_uint64), C.c_uint, C.c_char_p]
        lib.time_meshes.restype = None
        cases, repeats = 101, 1000
        samples = (C.c_uint64 * (cases * 2))()
        with replay.map_image(eboot) as mem:
            entries = None
            if filter_id:
                va = 0x844d00 if filter_id == 1 else 0x844e40
                lib.probe_override.restype = C.c_uint64
                lib.probe_override.argtypes = [C.c_uint64]
                target = lib.probe_override(va)
                if not target:
                    raise AssertionError(f"missing enhanced {mode} filter")
                entries = bytes(mem[va:va + 12]) + b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"
                print(f"Using original and enhanced {mode} filters")
            install_recorders(lib, mem)
            print("Instances/part  Allowed flags  Median ns/call before and after  Median paired speedup")
            for length, percent in ((1, 0), (5, 0), (1, 12), (0, 12), (5, 12), (23, 12), (0, 65), (23, 100)):
                lib.time_meshes(length, percent, cases, repeats, samples, filter_id, entries)
                before, after = samples[cases:], samples[:cases]
                ratio = median(a / b for a, b in zip(before, after))
                print(f"{length or 'mixed':>14} {percent:>13}% {median(before)/repeats:15.1f} {median(after)/repeats:16.1f} {ratio:19.3f}x")


if __name__ == "__main__":
    main(*sys.argv[1:])
