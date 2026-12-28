"""Run the geometry replay suites in separate processes, optionally with larger workloads."""
import argparse
import ctypes as C
import importlib
from pathlib import Path
import subprocess
import sys

import replay

MODES = {"gradual": 0, "daz": 0x40, "ftz": 0x8000, "both": 0x8040}

STRESS_CASES = {
    "frustum_query": 500_000,
    "visibility_append": 200_000,
    "visibility_records": 50_000,
    "occlusion": 250_000,
    "portal_coverage": 100_000,
    "havok_broadphase": 50_000,
    "havok_hull_ray": 100_000,
    "portal_raster": 100_000,
    "track_sample": 100_000,
    "blend_selection": 100_000,
    "point_projection": 250_000,
    "stored_bones": 100_000,
    "pose_ranges": 100_000,
    "havok_hull_points": 100_000,
    "havok_product": 500_000,
    "mesh_draw": 100_000,
    "object_draw": 500_000,
    "havok_transform": 1_000_000,
    "havok_support": 500_000,
    "mesh_visibility": 100_000,
    "instance_flags": 200_000,
    "bone_chain": 100_000,
    "object_bounds": 500_000,
    "sphere_segment": 500_000,
    "compose": 1_000_000,
    "polygon_batch": 50_000,
    "prism_volume": 50_000,
    "sphere_nine": 300_000,
    "packed_render_bounds": 500_000,
    "render_bounds": 500_000,
    "havok_transformed_hull": 65_536,
    "havok_convex": 500_000,
    "world_bones": 100_000,
    "bone_remap": 100_000,
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("--stress", action="store_true", help="use larger case counts")
    parser.add_argument("--o3", action="store_true", help="compile probes at -O3 instead of -O2")
    parser.add_argument("--cxx", choices=("clang++", "g++"), help="select the replay compiler")
    parser.add_argument("--denormals", choices=MODES, help="initial MXCSR mode in each worker")
    parser.add_argument("--only", choices=STRESS_CASES)
    args = parser.parse_args()
    if args.only:
        if args.o3:
            replay.OPTIMIZATION = "-O3"
        replay.CXX = args.cxx
        if args.denormals:
            with replay.tempdir() as tmp:
                mode = replay.build("geometry_mode.cpp", tmp)
                mode.geometry_denormals.argtypes = [C.c_uint]
                mode.geometry_denormals.restype = C.c_uint
                bits = MODES[args.denormals]
                if mode.geometry_denormals(bits) != bits:
                    raise RuntimeError(f"cannot select {args.denormals}")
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
