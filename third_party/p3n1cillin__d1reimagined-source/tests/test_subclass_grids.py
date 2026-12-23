# SPDX-License-Identifier: GPL-2.0-or-later
"""fixtures/56578/items/subclass-grid.tsv (the responder's subclass -> talent grid table): consistent
with the two committed tables it is joined from, and equal to a fresh derivation from the archived
manifest where one is available (D1_SUBCLASS_MANIFEST = d1-manifest-base.json.gz or world_en.sqlite,
or the item manager's own manifest folder). Without a manifest only the first part runs; it says so."""
import importlib.util
import os
from pathlib import Path
import sys
import unittest

REPO = Path(__file__).resolve().parents[1]
TOOL_DIR = REPO / "tools" / "item_manager"


def load():
    if str(TOOL_DIR) not in sys.path:
        sys.path.insert(0, str(TOOL_DIR))
    spec = importlib.util.spec_from_file_location("subclass_grids_under_test", TOOL_DIR / "subclass_grids.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def manifest_path():
    p = os.environ.get("D1_SUBCLASS_MANIFEST")
    if p and os.path.isfile(p):
        return p
    d = os.environ.get("D1_DIM_MANIFEST_DIR")
    if d and os.path.isfile(os.path.join(d, "d1-manifest-base.json.gz")):
        return os.path.join(d, "d1-manifest-base.json.gz")
    return None


class SubclassGrids(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.sg = load()
        cls.rows = [l.split("\t") for l in cls.sg.TABLE and open(cls.sg.TABLE, encoding="utf-8").read().splitlines()
                    if l and not l.startswith("#")][1:]

    def test_the_table_is_not_empty_and_covers_the_six_starting_and_second_subclasses(self):
        content = {int(r[0]): int(r[2]) for r in self.rows}
        for c, cls in ((708, 1), (709, 1), (710, 0), (711, 0), (712, 2), (713, 2)):
            self.assertEqual(content.get(c), cls, f"subclass content {c}")

    def test_every_row_joins_the_committed_tables(self):
        item = {int(h, 16): int(c) for h, c, *_ in self.sg._tsv("item-content-index.tsv")}
        grid = {int(h): int(i) for i, h in self.sg._tsv("talent-grid-index.tsv")}
        for content, h, cls, gh, gi in map(lambda r: tuple(map(int, r)), self.rows):
            self.assertEqual(item.get(h), content, f"item {h}")
            self.assertEqual(grid.get(gh), gi, f"grid {gh}")
            self.assertIn(cls, (0, 1, 2))

    def test_the_table_equals_a_fresh_derivation_from_the_manifest(self):
        path = manifest_path()
        if not path:
            self.skipTest("no manifest: set D1_SUBCLASS_MANIFEST (d1-manifest-base.json.gz or world_en.sqlite) "
                          "or D1_DIM_MANIFEST_DIR to re-derive subclass-grid.tsv")
        derived = [tuple(map(int, r)) for r in self.sg.derive(path)]
        self.assertTrue(derived, "the manifest names no subclass the client knows")
        self.assertEqual([tuple(map(int, r)) for r in self.rows], derived)


if __name__ == "__main__":
    unittest.main()
