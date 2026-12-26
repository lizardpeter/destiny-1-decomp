"""Compare enhanced mesh filters with a prior revision, without a game image.

    python3 tests/replay/bench_mesh_visibility.py defce64
"""
import ctypes as C
from pathlib import Path
import subprocess
import sys

import replay
from verify_mesh_visibility import FILE, FUNCTIONS, benchmark


def main(revision):
    replay.OPTIMIZATION = "-O3"
    with replay.tempdir() as tmp:
        source = subprocess.check_output(["git", "show", f"{revision}:enhanced/{FILE}"], cwd=replay.ROOT)
        previous = Path(tmp) / "previous.cpp"
        previous.write_bytes(b"""#define mesh_visibility_enhanced before_visibility
#define mesh_occlusion_enhanced before_occlusion
""" + source + b"""
extern "C" const void* previous_filter(bool occlusion) {
    using namespace d1::engine::gfx;
    return reinterpret_cast<const void*>(occlusion ? before_occlusion : before_visibility);
}
""")
        lib = replay.build("mesh_visibility_probe.cpp", tmp, [FILE, previous, "../enhanced/" + FILE])
        lib.previous_filter.argtypes = [C.c_bool]
        lib.previous_filter.restype = C.c_void_p
        lib.guard_filter.argtypes = [C.c_void_p, C.c_bool]
        lib.guard_filter.restype = C.c_uint
        for i, (_, _, name) in enumerate(FUNCTIONS):
            fn = lib.previous_filter(bool(i))
            if bad := lib.guard_filter(fn, bool(i)):
                raise AssertionError(f"{name} guard case {bad} differs")
            print(f"{name}: {revision} vs current, median ns per call and paired speedup", flush=True)
            benchmark(lib, fn, bool(i))


if __name__ == "__main__":
    main(sys.argv[1])
