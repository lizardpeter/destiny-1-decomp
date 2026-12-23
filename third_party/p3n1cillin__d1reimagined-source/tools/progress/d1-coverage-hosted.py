# SPDX-License-Identifier: GPL-2.0-or-later
"""Move activities that testers finished or checked on Our servers up the coverage register.

Usage:
  python tools/progress/d1-coverage-hosted.py <completions.tsv | https URL> [<mission-notes.tsv | https URL>]

Input: the hosted completions table (columns activity, world, runs_started, completions, first_date, last_date),
counts only, published daily by the VPS. An activity with completions > 0 has had its script reach completion in
a tester's game on Our servers. Such a row becomes "works in game"; a row this tool promoted earlier gets its counts
refreshed. No row is ever demoted. Then docs/COVERAGE.md section 21.2 (groups) and the activity counts line are
rewritten to match. Run tools/progress/d1-progress.py afterwards for the charts. Standard library only.

Optional second input: the testers' mission notes table (columns world, build, date, passed, failed), counts only,
from the mission notes that feed the #mission-status board. A note maps to the lowest activity index with that world
(ps4/fixtures/56578/worlds/activities.tsv). All checks passed makes the row "works in game"; some passed makes it at
least "partial". Rows the completions table already proved are left alone, and no row is ever demoted.
"""
import collections
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TSV = ROOT / "ps4/status/coverage.tsv"
DOC = ROOT / "docs/COVERAGE.md"
STATES = ["works in game", "partial", "offline only", "stub", "missing"]
MARK = "testers played it to the script's completion on Our servers"
NOTE = "testers' mission notes"
WORLDS = ROOT / "ps4/fixtures/56578/worlds/activities.tsv"
DATE = re.compile(r"^\d{4}-(0[1-9]|1[0-2])-(0[1-9]|[12]\d|3[01])$")
MONTHS ="Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec".split()


def day(iso):
    y, m, d = iso.split("-")
    return f"{int(d)} {MONTHS[int(m) - 1]} {y}"


def fetch(src):
    if not src.startswith("https://"):
        return Path(src).read_text(encoding="utf8")
    req = urllib.request.Request(src, headers={"User-Agent": "project-tiger-progress"})
    try:
        return urllib.request.urlopen(req, timeout=60).read().decode("utf8")
    except urllib.error.HTTPError as e:  # 404/503 until the first write: nothing to do yet
        print(f"no table at {src} yet (HTTP {e.code}); skipped")
        return ""


def read_notes(src):
    first = {}
    for ln in WORLDS.read_text(encoding="utf8").splitlines():
        f = ln.split("\t")
        if len(f) > 4 and f[0].isdigit() and f[4] not in first:
            first[f[4]] = f[0]
    notes = {}
    for ln in fetch(src).splitlines():
        f = ln.split("\t")
        if len(f) < 5 or not (f[3].isdigit() and f[4].isdigit()) or not DATE.match(f[2]) or f[0] not in first:
            continue
        idx = first[f[0]]
        if idx not in notes or f[2] >= notes[idx][3]:
            notes[idx] = (int(f[3]), int(f[4]), f[1], f[2])
    return notes


def read_completions(src):
    text = fetch(src)
    done = {}
    for ln in text.splitlines():
        f = ln.split("\t")
        if ln.startswith("#") or len(f) < 6 or not (f[0].isdigit() and f[2].isdigit() and f[3].isdigit()) \
                or not all(DATE.match(x) for x in f[4:6]):
            continue
        runs, comp = int(f[2]), int(f[3])
        if comp > 0:
            done[f[0]] = (comp, max(runs, comp), f[4], f[5])
    return done


def ranges(ids):
    ids, parts, i = sorted(ids), [], 0
    while i < len(ids):
        j = i
        while j + 1 < len(ids) and ids[j + 1] == ids[j] + 1:
            j += 1
        parts.append(str(ids[i]) if i == j else f"{ids[i]}-{ids[j]}")
        i = j + 1
    return ", ".join(parts)


def update(done, notes=None):
    notes = notes or {}
    lines = TSV.read_text(encoding="utf8").split("\n")
    hdr, out, acts, changed = None, [], [], 0
    for ln in lines:
        if not ln or ln.startswith("#"):
            out.append(ln)
            continue
        f = ln.split("\t")
        if hdr is None:
            hdr = f
            out.append(ln)
            continue
        r = dict(zip(hdr, f))
        if r["scope"] == "activity" and r["id"] in done and (r["state"] != "works in game" or r["evidence"].startswith(MARK)):
            comp, runs, first, last = done[r["id"]]
            ev = f"{MARK}: {comp} of {runs} hosted runs reached it, {day(first)} to {day(last)} (hosted activity-host logs; private)"
            if (r["state"], r["evidence"]) != ("works in game", ev):
                r.update(state="works in game", evidence=ev,
                         next_step="check each phase against the original; fix what testers report")
                changed += 1
        elif r["scope"] == "activity" and r["id"] in notes and not r["evidence"].startswith(MARK):
            ok, bad, build, when = notes[r["id"]]
            want = "works in game" if ok and not bad else "partial" if ok else None
            mine = r["evidence"].startswith(NOTE)
            if want and (mine or STATES.index(want) < STATES.index(r["state"])):
                if mine and STATES.index(r["state"]) < STATES.index(want):
                    want = r["state"]  # never demote
                ev = f"{NOTE}: {ok} check(s) pass, {bad} fail (build {build}, {day(when)})"
                if (r["state"], r["evidence"]) != (want, ev):
                    r.update(state=want, evidence=ev, next_step="fix what the notes list as failing; check each phase against the original")
                    changed += 1
        out.append("\t".join(r[h] for h in hdr))
        if r["scope"] == "activity":
            acts.append(r)
    TSV.write_text("\n".join(out), encoding="utf8", newline="")

    s = DOC.read_text(encoding="utf8")
    groups = collections.defaultdict(list)
    for r in acts:
        groups[(r["kind"], r["state"])].append(int(r["id"]))
    rows = [f"| {k} / {st} | {len(groups[(k, st)])} | {ranges(groups[(k, st)])} |"
            for k in sorted({k for k, _ in groups}) for st in STATES if groups.get((k, st))]
    m = list(re.finditer(r"(?:^\| [\w-]+ / [\w ]+ \| \d+ \| [\d, -]+ \|\r?\n)+", s, re.M))
    if len(m) != 1:
        sys.exit("docs/COVERAGE.md: expected one activity group table")
    nl = "\r\n" if "\r\n" in m[0].group(0) else "\n"
    s = s[:m[0].start()] + nl.join(rows) + nl + s[m[0].end():]
    c = collections.Counter(r["state"] for r in acts)
    want = ", ".join(f"{st} {c.get(st, 0)}" for st in STATES) + f". Total {len(acts)}."
    s, n = re.subn(r"Activity counts: [^\n]*?Total \d+\.", "Activity counts: " + want, s)
    if n != 1:
        sys.exit("docs/COVERAGE.md: expected one 'Activity counts:' line")
    DOC.write_text(s, encoding="utf8", newline="")
    return changed, want


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    changed, want = update(read_completions(sys.argv[1]), read_notes(sys.argv[2]) if len(sys.argv) == 3 else {})
    print(f"{changed} row(s) changed; activities: {want}")
