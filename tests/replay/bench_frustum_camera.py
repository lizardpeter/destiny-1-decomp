"""Measure complete frustum queries. Run with EBOOT and a baseline Git revision."""
import ctypes as C
from pathlib import Path
from statistics import median
import subprocess
import sys

import replay
from verify_frustum_query import FILE


def main(eboot, revision):
    replay.OPTIMIZATION = "-O3"
    with replay.tempdir() as tmp, replay.map_image(eboot):
        previous = Path(tmp) / "previous.cpp"
        source = subprocess.check_output(["git", "show", f"{revision}:enhanced/{FILE}"], cwd=replay.ROOT)
        previous.write_bytes(b"#define query_frustum_enhanced previous_query\n" + source)
        lib = replay.build("frustum_camera_bench.cpp", tmp, [FILE, previous, "../enhanced/" + FILE])
        lib.probe_imports()
        lib.time_cameras.argtypes = [C.c_int, C.c_bool, C.c_bool, C.c_int, C.c_int, C.POINTER(C.c_double)]
        lib.time_cameras.restype = C.c_int
        samples = 51
        times = (2 * samples * C.c_double)()
        for ortho in (False, True):
            for ranged in (False, True):
                for layout in range(3):
                    hits = lib.time_cameras(layout, ranged, ortho, samples, 80, times)
                    if hits < 0:
                        raise AssertionError(f"query failed or results differed ({hits})")
                    old, new = times[:samples], times[samples:]
                    ratio = median(b / a for a, b in zip(old, new))
                    print(f"{ortho=} {ranged=} {layout=} {hits=} {median(old):.2f} -> {median(new):.2f} us {ratio=:.3f}", flush=True)


if __name__ == "__main__":
    main(*sys.argv[1:])
