#!/usr/bin/env python3
"""The translation ratchet (AGENTS.md, "Native only: the translator may only shrink").

The console-translation code, the capture-and-replay renderer's above all, is measured by the markers in
records/translation_ratchet.tsv. Each marker's count over the code may only go down:

  python3 tools/translation_ratchet.py              check: fail if any count is above its baseline, or
                                                    below it (lower the baseline in the same commit)
  python3 tools/translation_ratchet.py --report     print the counts
  python3 tools/translation_ratchet.py --commits A..B
                                                    also check the commits in A..B: each one that changes
                                                    native/, enhanced/ or include/ code answers the native
                                                    check in its message, and a raised baseline names the
                                                    owner's approval

A baseline is raised only when the project owner explicitly asks for a translation change as a named
stopgap; the commit says so on a line starting "Owner-approved translation exception:".
"""
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TABLE = ROOT / "records" / "translation_ratchet.tsv"
CODE_DIRS = ("native", "enhanced", "include")
CODE_EXT = {".cpp", ".h", ".hpp", ".c", ".cc", ".inc"}
NATIVE_CHECK = ("Native check:", "Engine call:", "Gone:", "Ratchet:")
EXCEPTION = "Owner-approved translation exception:"


def read_table(text):
    rows = []
    lines = [l for l in text.splitlines() if l.strip() and not l.startswith("#")]
    header = lines[0].split("\t")
    for line in lines[1:]:
        cols = line.split("\t")
        if len(cols) != len(header):
            sys.exit(f"{TABLE.name}: bad row (want {len(header)} columns): {line[:80]}")
        rows.append(dict(zip(header, cols)))
    return rows


def files_for(spec):
    """The code files of a comma-separated list of files and folders; !path leaves one out."""
    out, without = [], [ROOT / p.strip()[1:] for p in spec.split(",") if p.strip().startswith("!")]
    for part in spec.split(","):
        if part.strip().startswith("!"):
            continue
        p = ROOT / part.strip()
        if p.is_file():
            out.append(p)
        elif p.is_dir():
            out += [f for f in sorted(p.rglob("*")) if f.suffix in CODE_EXT and "tests" not in f.parts]
    return [f for f in out if f not in without]


def count(row):
    if row["kind"] == "lines":
        return sum(len(f.read_text(errors="replace").splitlines()) for f in files_for(row["paths"]))
    rx = re.compile(row["pattern"])
    return sum(len(rx.findall(f.read_text(errors="replace"))) for f in files_for(row["paths"]))


def check_commits(rng):
    bad = []
    log = subprocess.run(["git", "-C", str(ROOT), "log", "--format=%H", rng], capture_output=True, text=True)
    if log.returncode != 0:
        print(f"translation ratchet: cannot read commits {rng}: {log.stderr.strip()}")
        return bad
    for sha in log.stdout.split():
        files = subprocess.run(["git", "-C", str(ROOT), "show", "--name-only", "--format=", sha],
                               capture_output=True, text=True).stdout.split()
        code = [f for f in files if f.split("/")[0] in CODE_DIRS and Path(f).suffix in CODE_EXT and "/tests/" not in f]
        msg = subprocess.run(["git", "-C", str(ROOT), "show", "-s", "--format=%B", sha], capture_output=True, text=True).stdout
        if code and not all(m in msg for m in NATIVE_CHECK):
            bad.append(f"{sha[:10]}: changes {len(code)} code file(s) but its message does not answer the native check "
                       "('Native check:' with 'Engine call:', 'Gone:' and 'Ratchet:' lines, AGENTS.md)")
        if "records/translation_ratchet.tsv" in files:
            diff = subprocess.run(["git", "-C", str(ROOT), "show", "--format=", "-U0", sha, "--",
                                   "records/translation_ratchet.tsv"], capture_output=True, text=True).stdout
            old = {l[1:].split("\t")[0]: l[1:].split("\t") for l in diff.splitlines() if l.startswith("-") and not l.startswith("---")}
            new = {l[1:].split("\t")[0]: l[1:].split("\t") for l in diff.splitlines() if l.startswith("+") and not l.startswith("+++")}
            for name, cols in new.items():
                if name in old:
                    try:
                        raised = int(cols[4]) > int(old[name][4])
                    except (ValueError, IndexError):
                        raised = False
                    if raised and EXCEPTION not in msg:
                        bad.append(f"{sha[:10]}: raises the baseline of '{name}' without '{EXCEPTION}'")
                elif EXCEPTION not in msg:
                    pass  # a new marker: more is measured, never a loosening
            for name in old:
                if name not in new and EXCEPTION not in msg:
                    # a marker may be dropped only when its count reached 0
                    try:
                        if int(old[name][4]) != 0:
                            bad.append(f"{sha[:10]}: drops marker '{name}' (baseline {old[name][4]}) before it reached 0")
                    except (ValueError, IndexError):
                        pass
    return bad


def main():
    rows = read_table(TABLE.read_text())
    report = "--report" in sys.argv
    failures = []
    for row in rows:
        n, base = count(row), int(row["baseline"])
        if report:
            print(f"{n:7d} / {base:7d}  {row['name']}")
        if n > base:
            failures.append(f"'{row['name']}' grew: {n} > baseline {base}. The translator may only shrink: "
                            f"replace it at the engine boundary instead ({row['replacement']}).")
        elif n < base:
            failures.append(f"'{row['name']}' shrank to {n} (baseline {base}): lower the baseline to {n} in "
                            f"{TABLE.relative_to(ROOT)} in this commit, so it cannot grow back.")
    if "--commits" in sys.argv:
        rng = sys.argv[sys.argv.index("--commits") + 1]
        failures += check_commits(rng)
    for f in failures:
        print("translation ratchet:", f)
    if not failures and not report:
        print(f"translation ratchet: {len(rows)} markers at or below their baselines")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
