# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/release/rolling_plan.py: next version and the "did the client side change" decision."""
import sys
import unittest
from datetime import datetime, timedelta, timezone
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools" / "release"))
import rolling_plan as rp  # noqa: E402

NOW = datetime(2026, 12, 12, 12, 0, tzinfo=timezone.utc)
OLD = NOW - timedelta(hours=7)
A, B, C = "a" * 40, "b" * 40, "c" * 40
RELEASE = "Project Tiger tester release 0.1.16\n\nSource commit (project-tiger-source): " + A + \
    "\nEmulator commit (project-tiger-shadps4, branch d1): " + B + "\n"
NOTES = "rolling\n\nBuilt by CI because: x.\n\nEmulator commit (project-tiger-shadps4, branch d1): " + C + \
    "\nSource commit (project-tiger-source): " + A + "\n\nCommits:\n- abc1234 fix\n"


class Plan(unittest.TestCase):
    def test_next_patch_sorts_numerically(self):
        self.assertEqual(rp.next_version(["v0.1.9", "v0.1.16", "weekly-2026-12-06", "v0.1.2"]), "0.1.17")
        self.assertEqual(rp.next_version(["v0.2.0", "v0.1.99"]), "0.2.1")

    def test_no_tags(self):
        with self.assertRaises(ValueError):
            rp.next_version(["weekly-1"])

    def test_tag_max_not_latest(self):
        # GitHub's "latest" can be an older tag (or a re-published one); the highest tag decides version and base
        self.assertEqual(rp.max_tag(["v0.1.17", "v0.1.9", "v0.1.16"]), "v0.1.17")
        self.assertEqual(rp.next_version(["v0.1.17", "v0.1.9", "v0.1.16"]), "0.1.18")

    def test_release_commits(self):
        self.assertEqual(rp.release_commits(RELEASE), (A, B))
        self.assertEqual(rp.release_commits("nothing"), (None, None))

    def test_commits_from_notes_before_zip(self):
        self.assertEqual(rp.merged_commits(NOTES, RELEASE), (A, C))
        self.assertEqual(rp.merged_commits("rolling\n", RELEASE), (A, B))
        self.assertEqual(rp.merged_commits("", ""), (None, None))

    def test_missing_source_commit_builds(self):
        self.assertTrue(rp.decide(None, B, B, [], OLD, NOW, 6)[0])
        self.assertTrue(rp.decide(A, B, B, None, OLD, NOW, 6)[0])

    def test_emulator_change_builds(self):
        self.assertTrue(rp.decide(A, B, C, [], OLD, NOW, 6)[0])

    def test_missing_emulator_commit_builds(self):
        self.assertTrue(rp.decide(A, None, B, [], OLD, NOW, 6)[0])

    def test_short_emulator_hash_matches(self):
        self.assertFalse(rp.decide(A, B, B[:7], [], OLD, NOW, 6)[0])

    def test_client_path_builds_others_do_not(self):
        self.assertTrue(rp.decide(A, B, B, ["tools/launcher/src/x.cpp"], OLD, NOW, 6)[0])
        self.assertTrue(rp.decide(A, B, B, ["ps4/profiles/a.env"], OLD, NOW, 6)[0])
        self.assertFalse(rp.decide(A, B, B, ["docs/STATUS.md", "ps4/d1-server/crates/x.rs", "tools/launcher_x/y"], OLD, NOW, 6)[0])

    def test_six_hour_limit(self):
        recent = NOW - timedelta(hours=5)
        self.assertFalse(rp.decide(A, B, C, [], recent, NOW, 6)[0])
        self.assertTrue(rp.decide(A, B, C, [], recent, NOW, 0)[0])


class PublicNotes(unittest.TestCase):
    def test_v0117_examples_dropped(self):
        lines = ["1111111 #838 bs-to-lua, the Lua BullShcript converter", "2222222 #837 Lua content layer",
                 "3333333 #836 launcher: faster start"]
        self.assertEqual(rp.public_commit_lines(lines), ["- 3333333 #836 launcher: faster start"])

    def test_other_patterns_case_insensitive(self):
        for subj in ("The Script Host starts", "script-host fix", "SCRIPT HOST", "read .ESP files", "LUA tables", "bullshcript v2"):
            self.assertFalse(rp.public_subject(subj), subj)
        self.assertTrue(rp.public_subject("evaluate the lualike thing"))
        self.assertTrue(rp.public_subject("fix respawn"))

    def test_prefix_rule(self):
        for subj in ("script-host: x", "scripts: tidy", "Story-Gen: y", "scripts : z"):
            self.assertFalse(rp.public_subject(subj), subj)
        self.assertTrue(rp.public_subject("launcher: scripts folder is shown"))
        self.assertTrue(rp.public_subject("scriptsmith tweak"))

    def test_kept_in_order(self):
        lines = ["aaa1111 one", "bbb2222 scripts: no", "ccc3333 two", "ddd4444 three"]
        self.assertEqual(rp.public_commit_lines(lines), ["- aaa1111 one", "- ccc3333 two", "- ddd4444 three"])

    def test_all_dropped_fallback(self):
        self.assertEqual(rp.public_commit_lines(["aaa1111 Lua thing", "bbb2222 story-gen: x"]), ["Fixes and improvements."])
        self.assertEqual(rp.public_commit_lines([]), ["Fixes and improvements."])


if __name__ == "__main__":
    unittest.main()
