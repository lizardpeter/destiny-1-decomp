"""Hand-written docs must not name the latest build: link the GitHub release instead."""
import re
import subprocess
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CLAIM = re.compile(r"(is the latest|latest (tester )?build)", re.I)
VERSION = re.compile(r"\b0\.1\.\d+\b")
DATED = re.compile(r"^\W*(\d{1,2} [A-Z][a-z]+|[A-Z][a-z]+ \d{1,2}|\d{4}-\d\d-\d\d)")


class DocsCurrent(unittest.TestCase):
    def test_no_hand_written_latest_build(self):
        files = subprocess.run(["git", "ls-files", "*.md"], cwd=ROOT, capture_output=True,
                               text=True, check=True).stdout.split("\n")
        bad = []
        for name in filter(None, files):
            if name.startswith(("notes/", "docs/progress/")) or name in ("docs/PROGRESS.md", "CHANGELOG.md"):
                continue
            for n, line in enumerate((ROOT / name).read_text(encoding="utf-8").splitlines(), 1):
                if CLAIM.search(line) and VERSION.search(line) and not DATED.match(line):
                    bad.append(f"{name}:{n}")
        self.assertFalse(bad, "name the GitHub releases/latest link, not a version: " + ", ".join(bad))


if __name__ == "__main__":
    unittest.main()
