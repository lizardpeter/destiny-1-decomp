"""Compare frustum loops with a given revision. No original game image required.

    python3 tests/replay/bench_frustum.py fb576c2
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]


def main(revision):
    path = "enhanced/external_libraries/umbra/frustum_query.cpp"
    source = subprocess.check_output(["git", "show", f"{revision}:{path}"], cwd=ROOT)
    with tempfile.TemporaryDirectory() as folder:
        previous = Path(folder) / "previous.cpp"
        previous.write_bytes(b"#define query_frustum_enhanced baseline_query\n" + source + b"""
namespace umbra {
void baseline(const ObjectTests& t, ObjectList* out) { test_objects_wide(t, out); }
}
""")
        exe = Path(folder) / "frustum"
        subprocess.run([os.environ.get("CXX", "g++"), "-std=c++20", "-O3", "-march=x86-64-v3", "-ffp-contract=off",
                        "-Iinclude", "-DCOMPARE_BASELINE", "tests/replay/frustum_loop_test.cpp",
                        previous, "-o", exe], cwd=ROOT, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main(sys.argv[1])
