# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
"""The released servers must not read a path of the machine that built them (local play refused to start in 0.1.30)."""

import re
import unittest
from pathlib import Path

CRATES = Path(__file__).resolve().parents[1] / "ps4" / "d1-server" / "crates"
# Reached only when a knob is `1` or unset for a checkout; the released profiles name a folder.
CHECKOUT_DEFAULTS = {"d1-activity-host/src/encounter_framework.rs": 1, "d1-responder/src/mp.rs": 1}


class BuildMachinePaths(unittest.TestCase):
    def test_the_servers_name_no_folder_of_the_build_machine(self):
        for crate in ("d1-activity-host", "d1-responder", "d1-relay"):
            for path in sorted((CRATES / crate / "src").rglob("*.rs")):
                if path.name.endswith("_tests.rs"):  # a test module in a file of its own
                    continue
                code = re.split(r"^#\[cfg\(test\)\]\s*$", path.read_text(encoding="utf-8"), maxsplit=1, flags=re.M)[0]
                name = path.relative_to(CRATES).as_posix()
                with self.subTest(file=name):
                    self.assertEqual(code.count('env!("CARGO_MANIFEST_DIR")'), CHECKOUT_DEFAULTS.get(name, 0))


if __name__ == "__main__":
    unittest.main()
