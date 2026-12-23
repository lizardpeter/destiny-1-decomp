# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/progress/d1-coverage-hosted.py: promotes finished activities, never demotes, keeps the doc in step."""
import importlib.util
import shutil
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("cov_hosted", ROOT / "tools/progress/d1-coverage-hosted.py")
cov = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cov)


class CoverageHosted(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        cov.TSV, cov.DOC = self.tmp / "coverage.tsv", self.tmp / "COVERAGE.md"
        shutil.copy(ROOT / "ps4/status/coverage.tsv", cov.TSV)
        shutil.copy(ROOT / "docs/COVERAGE.md", cov.DOC)

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def rows(self):
        lines = [ln.split("\t") for ln in cov.TSV.read_text(encoding="utf8").split("\n") if ln and not ln.startswith("#")]
        return {(f[0], f[1]): dict(zip(lines[0], f)) for f in lines[1:]}

    def test_promotes_and_is_idempotent(self):
        before = self.rows()
        target = next(k[1] for k, r in before.items() if k[0] == "activity" and r["state"] == "stub")
        src = self.tmp / "c.tsv"
        src.write_text(f"activity\tworld\truns_started\tcompletions\tfirst_date\tlast_date\n{target}\tw\t4\t2\t2026-12-14\t2026-12-20\n"
                       f"{target}9999\tw\t1\t0\t2026-12-14\t2026-12-14\n", encoding="utf8")
        changed, _ = cov.update(cov.read_completions(str(src)))
        self.assertEqual(changed, 1)
        r = self.rows()[("activity", target)]
        self.assertEqual(r["state"], "works in game")
        self.assertIn("2 of 4 hosted runs", r["evidence"])
        self.assertEqual(cov.update(cov.read_completions(str(src)))[0], 0)
        self.assertIn("works in game " + str(sum(1 for x in self.rows().values() if x["scope"] == "activity" and x["state"] == "works in game")),
                      cov.DOC.read_text(encoding="utf8"))

    def test_mission_notes(self):
        rows = self.rows()
        worlds = {}
        for ln in (ROOT / "ps4/fixtures/56578/worlds/activities.tsv").read_text(encoding="utf8").splitlines():
            f = ln.split("\t")
            if len(f) > 4 and f[0].isdigit():
                worlds.setdefault(f[4], f[0])
        stub = [(w, i) for w, i in worlds.items() if rows.get(("activity", i), {}).get("state") in ("stub", "offline only")][:2]
        (w1, i1), (w2, i2) = stub
        src = self.tmp / "n.tsv"
        src.write_text(f"world\tbuild\tdate\tpassed\tfailed\n{w1}\t0.1.20\t2026-12-18\t3\t0\n{w2}\t0.1.20\t2026-12-18\t2\t4\n"
                       "no_such_world\t0.1.20\t2026-12-18\t5\t0\n", encoding="utf8")
        changed, _ = cov.update({}, cov.read_notes(str(src)))
        self.assertEqual(changed, 2)
        self.assertEqual(self.rows()[("activity", i1)]["state"], "works in game")
        self.assertEqual(self.rows()[("activity", i2)]["state"], "partial")
        src.write_text(f"world\tbuild\tdate\tpassed\tfailed\n{w1}\t0.1.21\t2026-12-19\t1\t2\n", encoding="utf8")
        cov.update({}, cov.read_notes(str(src)))
        self.assertEqual(self.rows()[("activity", i1)]["state"], "works in game")  # a later note never demotes

    def test_never_demotes(self):
        work = [k[1] for k, r in self.rows().items() if k[0] == "activity" and r["state"] == "works in game"]
        src = self.tmp / "c.tsv"
        src.write_text("".join(f"{i}\tw\t3\t0\t2026-12-14\t2026-12-14\n" for i in work), encoding="utf8")
        self.assertEqual(cov.update(cov.read_completions(str(src)))[0], 0)
        self.assertTrue(all(self.rows()[("activity", i)]["state"] == "works in game" for i in work))


if __name__ == "__main__":
    unittest.main()
