#!/usr/bin/env python3
"""Run every native replay test and check records/functions.tsv against the results.

    python3 tests/replay/run.py <eboot.bin>                  run all verify_*.py, write build/replay-results.tsv
    python3 tests/replay/run.py <eboot.bin> --check-records  also fail if a record claims matches or integrated
                                                             for a function no passing test covers

Each test module runs in a process of its own (the image is mapped at a fixed address).
"""
import csv
import importlib
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]
LADDER = ["located", "named", "typed", "decompiled", "compiles", "matches", "integrated"]


def main():
    eboot, check = sys.argv[1], "--check-records" in sys.argv
    sys.path.insert(0, str(HERE))
    passed, failed = set(), []
    for path in sorted(HERE.glob("verify_*.py")):
        functions = importlib.import_module(path.stem).FUNCTIONS
        # main() called here, not left to the file: one without a "__main__" part would do nothing and pass
        r = subprocess.run([sys.executable, "-c", f"import sys, {path.stem} as t; t.main(sys.argv[1])", eboot], cwd=HERE)
        if r.returncode == 0:
            passed |= {(b, va) for b, va, _ in functions}
        else:
            failed.append(path.name)
        print(f"{path.name}: {'passed' if r.returncode == 0 else 'FAILED'}", flush=True)
    out = ROOT / "build" / "replay-results.tsv"
    out.parent.mkdir(exist_ok=True)
    out.write_text("build\tva\tresult\n" + "".join(f"{b}\t{va}\tpassed\n" for b, va in sorted(passed)))
    problems = [f"{f} failed" for f in failed]
    if check:
        with open(ROOT / "records" / "functions.tsv", newline="") as f:
            for r in csv.DictReader(f, delimiter="\t"):
                if LADDER.index(r["status"]) >= LADDER.index("matches") and (r["build"], r["va"]) not in passed:
                    problems.append(f"functions.tsv: {r['build']} {r['va']} is {r['status']} but no passing test covers it")
    for p in problems:
        print(p)
    sys.exit(1 if problems else 0)


if __name__ == "__main__":
    main()
