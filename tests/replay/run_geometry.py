"""Run the geometry replay suites in separate processes, optionally with larger workloads."""
import argparse
import importlib
from pathlib import Path
import subprocess
import sys

import replay

STRESS_CASES = {
    "frustum_query": 500_000,
    "mesh_draw": 100_000,
    "object_draw": 500_000,
    "havok_transform": 1_000_000,
    "havok_support": 500_000,
    "mesh_visibility": 100_000,
    "bone_chain": 100_000,
    "object_bounds": 500_000,
    "sphere_segment": 500_000,
    "compose": 1_000_000,
    "polygon_batch": 50_000,
    "sphere_nine": 300_000,
    "render_bounds": 500_000,
    "havok_convex": 500_000,
    "bone_remap": 100_000,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("--stress", action="store_true", help="use larger case counts")
    parser.add_argument("--o3", action="store_true", help="compile probes at -O3 instead of -O2")
    parser.add_argument("--only", choices=STRESS_CASES)
    args = parser.parse_args()
    if args.only:
        if args.o3:
            replay.OPTIMIZATION = "-O3"
        suite = importlib.import_module("verify_" + args.only)
        if args.stress:
            suite.CASES = STRESS_CASES[args.only]
        print(f"{args.only} {replay.OPTIMIZATION}, {suite.CASES:,} cases", flush=True)
        suite.main(str(args.eboot))
        return
    for name in STRESS_CASES:
        subprocess.run([sys.executable, __file__, *sys.argv[1:], "--only", name], check=True)


if __name__ == "__main__":
    main()
