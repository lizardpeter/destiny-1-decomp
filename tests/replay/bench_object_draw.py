"""Compare the enhanced drawing of a skeleton with an earlier enhanced revision.

    python3 tests/replay/bench_object_draw.py EBOOT fb576c2

Runs paired samples of the bone component, including its call into a synthetic pose source.
"""
import ctypes as C
from pathlib import Path
from statistics import median
import struct
import subprocess
import sys

import replay


def main(eboot, revision):
    path = "evil/shared/engine/source/omaha/objects/object_draw.cpp"
    source = subprocess.check_output(["git", "show", f"{revision}:enhanced/{path}"], cwd=replay.ROOT)
    overrides = ("object_matrix", "skinned_extract_make", "component_root", "component_bones")
    with replay.tempdir() as tmp:
        previous = Path(tmp) / "before.cpp"
        previous.write_bytes("".join(f"#define {fn}_enhanced {fn}_before\n" for fn in overrides).encode() + source)
        lib = replay.build("object_draw_bench.cpp", tmp, [path, previous, "../enhanced/" + path])
        lib.probe_allocate.restype = C.c_uint64
        lib.time_bones.argtypes = [C.c_uint] * 4 + [C.c_bool, C.POINTER(C.c_uint64)]
        lib.time_bones.restype = C.c_bool
        pairs, calls = 61, 1024
        samples = (C.c_uint64 * (pairs * 2))()
        with replay.map_image(eboot) as mem:
            mem[0x76040:0x76040 + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_allocate()) + b"\xff\xe0"
            print("Ranges   Median ns/pose before and after    Median paired speedup")
            for n, split, cold in ((1, 0, False), (7, 0, False), (8, 0, False), (15, 0, False), (25, 0, False),
                                   (40, 25, False), (40, 0, False), (128, 0, False), (255, 0, False),
                                   (40, 0, True), (128, 0, True)):
                if not lib.time_bones(n, split, pairs, calls, cold, samples):
                    raise AssertionError(f"result differs for {n} bones, split at {split}")
                before, after = samples[pairs:], samples[:pairs]
                label = f"{split}+{n-split}" if split else str(n)
                if cold:
                    label += " new"
                ratio = median(a / b for a, b in zip(before, after))
                print(f"{label:<8} {median(before)/calls:12.1f} {median(after)/calls:14.1f} {ratio:20.3f}x")


if __name__ == "__main__":
    main(*sys.argv[1:])
