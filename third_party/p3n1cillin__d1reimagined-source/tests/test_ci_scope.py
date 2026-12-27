# SPDX-License-Identifier: GPL-2.0-or-later
"""Which CI jobs a pull request may skip: only those that never read a file it changes."""
import re
import runpy
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCOPE = runpy.run_path(str(ROOT / ".github/scripts/ci_scope.py"))


def skipped(*paths):
    return {job for job, skip in SCOPE["skips"](list(paths)).items() if skip}


class CiScope(unittest.TestCase):
    def test_a_job_is_skipped_only_when_no_changed_file_concerns_it(self):
        self.assertEqual(skipped("native/src/vk.c", "docs/STATUS.md", "tests/test_x.py"), {"rust", "scripts", "launcher", "website"})
        self.assertEqual(skipped("ps4/scripts/56578/moon_raid_1/es/a.es"), {"launcher", "website"})
        self.assertEqual(skipped("ps4/d1-server/crates/d1-relay/src/ws.rs"), {"scripts", "launcher", "website"})
        self.assertEqual(skipped("tools/launcher/src/json.cpp"), {"rust", "scripts", "website"})
        self.assertEqual(skipped("tools/launcher/src/json.cpp", "ps4/d1-server/Cargo.lock"), {"scripts", "website"})

    def test_folders_read_by_another_group_still_run_it(self):
        self.assertEqual(skipped("tools/script-host/src/session.mjs"), {"launcher", "website"})  # d1-activity-host replays scripts through it
        self.assertEqual(skipped("branding/logo.ico"), {"website"})  # in the launcher's destiny.rc
        self.assertEqual(skipped("tools/ps4_setup/d1-worlds.mjs"), {"website"})  # imported by the script tests
        self.assertEqual(skipped("tools/check.py"), {"website"})  # runs the Rust tests on Windows

    def test_the_website_job_runs_only_for_the_website_and_the_ci_files(self):
        self.assertEqual(skipped("website/worker/index.mjs"), {"rust", "scripts", "launcher"})
        self.assertNotIn("website", skipped("website/README.md", "docs/STATUS.md"))
        self.assertNotIn("website", skipped(".github/workflows/ci.yml"))

    def test_everything_else_runs_everything(self):
        for paths in (["README.md"], ["ps4/profiles/full-game.env"], ["nativeX/a.c"], ["ps4/fixtures/56578/incidents-56578.tsv"]):
            self.assertEqual(skipped(*paths), {"website"}, paths)
        for paths in ([], [".github/workflows/ci.yml", "native/a.c"]):
            self.assertFalse(skipped(*paths), paths)

    def test_the_workflow_uses_every_group_and_skips_no_matrix_job(self):
        text = (ROOT / ".github/workflows/ci.yml").read_text(encoding="utf-8")
        jobs = dict(re.findall(r"^  ([\w-]+):\n(.*?)(?=^  [\w-]+:\n|\Z)", text, re.S | re.M))
        for job in [*SCOPE["UNREAD"], *SCOPE["ONLY"]]:
            self.assertIn(f"skip_{job}: ${{{{ steps.scope.outputs.skip_{job} }}}}", jobs["inputs"])
        gated = {name: body for name, body in jobs.items() if re.search(r"^    if: .*outputs\.skip_", body, re.M)}
        self.assertEqual(set(gated), {"rust-workspace", "rust-workspace-windows", "clippy", "script-host", "launcher-ui", "launcher-cpp", "website"})
        for name, body in gated.items():
            self.assertIn("needs: inputs\n    if: always() && !cancelled() && needs.inputs.outputs.skip_", body, name)
            self.assertNotIn("matrix:", body, name)  # a skipped matrix job never reports its required checks

        # The package matrix must still report both names. Only skip individual
        # steps, and run all the work if the base revision gave no decision.
        package = jobs["rust-package-tools"]
        self.assertIn("needs: inputs\n    if: always() && !cancelled()\n", package)
        self.assertIn("os: [ubuntu-latest, windows-latest]", package)
        steps = package.split("\n      - ")[1:]
        self.assertIn("if: needs.inputs.outputs.skip_rust == 'true'", steps[0])
        self.assertIn("working-directory: .", steps[0])
        self.assertEqual(len(steps[1:]), 4)
        for step in steps[1:]:
            self.assertIn("if: needs.inputs.outputs.skip_rust != 'true'", step)

    def test_package_and_tracer_changes_still_run_rust(self):
        for path in ("ps4/d1-trace/Cargo.lock", "ps4/d1-trace/src/lib.rs",
                     "ps4/d1-server/crates/d1-pkg/src/lib.rs", "ps4/d1-server/crates/d1-run/src/lib.rs",
                     "ps4/capture-rig/builds.json", ".github/workflows/ci.yml"):
            self.assertNotIn("rust", skipped("native/src/draw.c", path), path)

    def test_a_website_change_is_never_merged_by_itself(self):
        # The website job is no required check, so auto-merge must stay off for it.
        for workflow, rule in (("triage.yml", "n.startsWith('website/')"), ("sweep.yml", r"website\/")):
            self.assertIn(rule, (ROOT / ".github/workflows" / workflow).read_text(encoding="utf-8"), workflow)


if __name__ == "__main__":
    unittest.main()
