# SPDX-License-Identifier: GPL-2.0-or-later
"""Decides whether the rolling tester release should be built now, and which version it gets.

Used by .github/workflows/rolling-release.yml. Pure decisions live in functions (tested in
tests/test_rolling_plan.py); main() reads git and prints key=value lines for the workflow:
  max-tag                       prints the highest vX.Y.Z tag (the release everything is compared with)
  filter-commits                reads "<sha> <subject>" lines on stdin, prints the public "- <sha> <subject>" notes list
  plan ...                      build=true|false  reason=<text>  version=<X.Y.Z>  tag=<vX.Y.Z>  range=<old..new>

A build is due when the emulator commit differs from the one the last release records, or the source changed under
CLIENT_PATHS since that release's source commit. The release records both as "Source commit (...): <sha>" and
"Emulator commit (...): <sha>" lines, in its notes (the rolling workflow writes them) or in the RELEASE.txt inside its
zip (older releases). A missing line counts as changed. The next version is the highest vX.Y.Z tag with its patch
raised by one (the launcher compares major, minor, patch numerically), and the diff base is that same tag's release.
Publishing is refused inside MIN_HOURS of that release.
"""
import argparse
import re
import subprocess
import sys
from datetime import datetime, timedelta, timezone

CLIENT_PATHS = ("tools/launcher/", "tools/ps4_setup/", "linux/", "ps4/profiles/", "ps4/scripts/", "tools/release/")
HIDDEN_SUBJECT_RE = re.compile(r"\blua\b|bs-to-lua|script-host|script host|bullshcript|\.esp\b", re.I)
HIDDEN_PREFIXES = ("script-host", "scripts", "story-gen")
NO_PUBLIC_COMMITS = "Fixes and improvements."
TAG_RE = re.compile(r"^v(\d+)\.(\d+)\.(\d+)$")


def max_tag(tags):
    """The highest vX.Y.Z tag; non-matching tags are ignored."""
    best = None
    for t in tags:
        m = TAG_RE.match(t.strip())
        if m:
            v = tuple(int(x) for x in m.groups())
            if best is None or v > best[0]:
                best = (v, t.strip())
    if best is None:
        raise ValueError("no vX.Y.Z release tag to count from")
    return best[1]


def next_version(tags):
    """The next patch after the highest vX.Y.Z tag."""
    major, minor, patch = (int(x) for x in TAG_RE.match(max_tag(tags)).groups())
    return "%d.%d.%d" % (major, minor, patch + 1)


def release_commits(text):
    """(source commit, emulator commit) from release notes or a RELEASE.txt; None for a missing line."""
    s = re.search(r"^Source commit \([^)]*\): *([0-9a-f]{7,40})", text, re.M)
    e = re.search(r"^Emulator commit \([^)]*\): *([0-9a-f]{7,40})", text, re.M)
    return (s.group(1) if s else None, e.group(1) if e else None)


def merged_commits(*texts):
    """First value found for each commit across the texts (release notes first, then RELEASE.txt)."""
    src = emu = None
    for t in texts:
        s, e = release_commits(t or "")
        src, emu = src or s, emu or e
    return src, emu


def same_commit(a, b):
    a, b = (a or "").lower(), (b or "").lower()
    return bool(a and b and (a.startswith(b) or b.startswith(a)))


def client_files(changed):
    return [p for p in changed if p.startswith(CLIENT_PATHS)]


def too_soon(last_published, now, min_hours):
    return min_hours > 0 and now - last_published < timedelta(hours=min_hours)


def decide(src_last, emu_last, emu_head, changed, last_published, now, min_hours):
    """(build, reason). `changed` is None when no diff could be made. A missing commit counts as changed."""
    if too_soon(last_published, now, min_hours):
        return False, "the last release is under %g h old" % min_hours
    if not src_last or changed is None:
        return True, "the last release records no source commit"
    if not same_commit(emu_last, emu_head):
        return True, "the emulator commit changed"
    hits = client_files(changed)
    if hits:
        return True, "client-side files changed (%d, e.g. %s)" % (len(hits), hits[0])
    return False, "nothing client-side changed"


def public_subject(subject):
    """False for engine-work subjects that release notes must not list."""
    if HIDDEN_SUBJECT_RE.search(subject):
        return False
    return not (":" in subject and subject.split(":", 1)[0].strip().lower() in HIDDEN_PREFIXES)


def public_commit_lines(lines):
    """`- <sha> <subject>` for each "<sha> <subject>" line that may be public, in order; a fallback line if none."""
    out = []
    for line in lines:
        line = line.rstrip("\r\n")
        if line.strip() and public_subject(line.partition(" ")[2]):
            out.append("- " + line)
    return out or [NO_PUBLIC_COMMITS]


def _git(repo, *args):
    return subprocess.run(["git", "-C", repo, *args], check=True, capture_output=True, text=True).stdout


def _read(path):
    if not path:
        return ""
    try:
        with open(path, encoding="utf-8") as f:
            return f.read()
    except OSError:
        return ""


def main(argv=None):
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("max-tag")
    m.add_argument("--repo", default=".")
    sub.add_parser("filter-commits")
    p = sub.add_parser("plan")
    p.add_argument("--repo", default=".")
    p.add_argument("--last-published", required=True, help="ISO time the highest-tag release was published")
    p.add_argument("--notes-file", help="that release's notes")
    p.add_argument("--release-txt", help="the RELEASE.txt of its zip (may be missing or empty)")
    p.add_argument("--emulator-head", required=True, help="the emulator commit this build would carry")
    p.add_argument("--min-hours", type=float, default=6)
    a = ap.parse_args(argv)
    if a.cmd == "filter-commits":
        print("\n".join(public_commit_lines(sys.stdin.read().splitlines())))
        return 0
    tags = _git(a.repo, "tag", "--list", "v*").split()
    if a.cmd == "max-tag":
        print(max_tag(tags))
        return 0
    version = next_version(tags)
    src_last, emu_last = merged_commits(_read(a.notes_file), _read(a.release_txt))
    changed, rng = None, ""
    if src_last:
        try:
            changed = _git(a.repo, "diff", "--name-only", src_last, "HEAD").split("\n")
            rng = "%s..%s" % (src_last, _git(a.repo, "rev-parse", "HEAD").strip())
        except subprocess.CalledProcessError:
            changed = None
    published = datetime.fromisoformat(a.last_published.replace("Z", "+00:00"))
    build, reason = decide(src_last, emu_last, a.emulator_head, changed, published, datetime.now(timezone.utc), a.min_hours)
    for k, v in (("build", str(build).lower()), ("reason", reason), ("version", version), ("tag", "v" + version), ("range", rng)):
        print("%s=%s" % (k, v))
    return 0


if __name__ == "__main__":
    sys.exit(main())
