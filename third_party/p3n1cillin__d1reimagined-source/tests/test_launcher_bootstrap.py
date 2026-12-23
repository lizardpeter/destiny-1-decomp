# SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors
# SPDX-License-Identifier: GPL-2.0-or-later
"""linux/d1-bootstrap.sh: the starters run it, the release scripts ship it, its pins are well formed. Offline; nothing is downloaded."""
import re
import subprocess
import unittest
from pathlib import Path

from test_macos_tools import find_bash

ROOT = Path(__file__).resolve().parents[1]
BOOT = (ROOT / "linux" / "d1-bootstrap.sh").read_text(encoding="utf-8")


class Bootstrap(unittest.TestCase):
    def test_syntax(self):
        # Windows runners' plain "bash" is a WSL stub with no distribution: find_bash picks Git for Windows' bash.
        bash = find_bash()
        if not bash:
            self.skipTest("no bash")
        subprocess.run([bash, "-n"], input=BOOT.replace("\r\n", "\n"), text=True, check=True)

    def test_python_builds_are_pinned_by_sha256_for_all_four_platforms(self):
        sums = re.findall(r"^([0-9a-f]{64}) (\S+)$", BOOT, re.M)
        self.assertEqual(sorted(t for _, t in sums), ["aarch64-apple-darwin", "aarch64-unknown-linux-gnu",
                                                      "x86_64-apple-darwin", "x86_64-unknown-linux-gnu"])

    def test_every_qt_package_is_version_pinned(self):
        pins = re.search(r'^PYQT_PINS="([^"]+)"', BOOT, re.M).group(1).split()
        self.assertGreaterEqual(len(pins), 5)
        self.assertTrue(all(re.fullmatch(r"PyQt6[\w-]*==\d+(\.\d+)+", p) for p in pins), pins)

    def test_the_downloaded_python_is_checked_before_it_is_unpacked_and_never_piped_to_a_shell(self):
        self.assertLess(BOOT.index('!= "$want"') if '!= "$want"' in BOOT else BOOT.index('== "$want"'), BOOT.index("tar -xzf"))
        self.assertNotRegex(BOOT, r"\|\s*(ba)?sh\b")

    def test_starters_and_release_scripts_use_it(self):
        self.assertIn("d1-bootstrap.sh", (ROOT / "macos" / "Play-macOS.command").read_text(encoding="utf-8"))
        self.assertIn("d1-bootstrap.sh", (ROOT / "linux" / "make-linux-release.sh").read_text(encoding="utf-8"))
        self.assertIn("d1-bootstrap.sh", (ROOT / "macos" / "make-macos-release.sh").read_text(encoding="utf-8"))

    def test_no_package_manager_prints_the_list_and_continues(self):
        self.assertIn("Please install:", BOOT)
        self.assertIn("Continuing.", BOOT)


if __name__ == "__main__":
    unittest.main()


class Gating(unittest.TestCase):
    def test_both_runners_drop_the_teleport_outside_the_test_modes_and_write_the_language_atomically(self):
        for name in ("linux/d1-linux.sh", "macos/d1-mac.sh"):
            text = (ROOT / name).read_text(encoding="utf-8")
            self.assertIn('[[ "${D1_LAUNCHER_SERVERS:-}" == test* ]] || unset D1_TELEPORT', text, name)
            self.assertIn("os.replace(tmp, path)", text, name)
            self.assertIn('gen.get("console_language") == lang', text, name)

    def test_the_python_is_unpacked_aside_and_moved_into_place(self):
        self.assertIn('mv "$tmp/unpacked" "$dir"', BOOT)
