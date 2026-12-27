# SPDX-License-Identifier: GPL-2.0-or-later
"""D1_AH_SENSE_SCHEMAS, the activity host's udt 6 kind -> B tag map.

- Every copy of the setting in the tree (profiles, hosting sessions, the launcher, notes, lab
  scripts; lab/history excluded) is the same KIND:TAG list, with no kind twice.
- With the owned 56578 packages (D1_PACKAGES, or D1_ROOT; and Blam Network's tiger build, D1_TIGER
  or below D1_ROOT) the list equals what the game's own content says: every sensor host definition
  carries its kind (the sensor head's type) and its `sense_schema`, the B tag. Without them that
  test is skipped and says why.
"""
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

REPO = Path(__file__).resolve().parents[1]
WORLDS = REPO / 'tools' / 'ps4_setup' / 'd1-worlds.mjs'
SKIP_DIRS = {'.git', 'target', 'node_modules', '__pycache__'}
TEXT = {'.env', '.ps1', '.md', '.sh', '.py', '.rs', '.txt', '.tsv', '.yml', '.yaml', '.toml', '.json', '.example'}
PAIR = r'(?:0x)?[0-9A-Fa-f]+:0x[0-9A-Fa-f]+'
SETTING = re.compile(r'D1_AH_SENSE_SCHEMAS=((?:%s,?)+)' % PAIR)

# Prints {kind: [distinct non-null B tags]} over every sensor host definition of every world.
DERIVE = """
import { pathToFileURL } from 'node:url';
const m = await import(pathToFileURL(process.argv[2]).href);
const g = m.loadGibbon(process.argv[4]);
const set = g.c_package_set.open_directory(process.argv[3]);
const { bundles } = m.readWorlds(g, set, []);
const out = {};
for (const b of Object.values(bundles)) {
  if (!b) continue;
  for (const lg of b.lookups) for (const [, type, , tag] of lg.rows) {
    out[type] ??= new Set();
    if (tag) out[type].add(tag);
  }
}
console.log(JSON.stringify(Object.fromEntries(Object.entries(out).map(([k, v]) => [k, [...v]]))));
"""


def parse(spec):
    """KIND:TAG,... as {kind: tag}; a kind twice is an error."""
    out = {}
    for item in spec.strip(',').split(','):
        kind, tag = item.split(':')
        kind, tag = int(kind, 0), int(tag, 16)
        assert kind not in out, f'kind {kind:#x} twice in {spec}'
        out[kind] = tag
    return out


def copies():
    """[(relative path, line number, spec)] for every setting in the tree, lab/history aside."""
    found = []
    for root, dirs, files in os.walk(REPO):
        rel_root = Path(root).relative_to(REPO)
        dirs[:] = [d for d in dirs if d not in SKIP_DIRS and (rel_root / d).as_posix() not in ('lab/history', 'emulator')]
        for name in files:
            path = Path(root) / name
            if path.suffix not in TEXT:
                continue
            try:
                lines = path.read_text(encoding='utf-8-sig').splitlines()
            except (OSError, UnicodeDecodeError):
                continue
            for n, line in enumerate(lines, 1):
                for match in SETTING.finditer(line):
                    found.append((path.relative_to(REPO).as_posix(), n, match.group(1)))
    return found


class SenseSchemas(unittest.TestCase):
    def test_every_copy_is_the_same_list(self):
        found = copies()
        paths = {p for p, _, _ in found}
        for want in ('ps4/profiles/lab-base.env', 'ps4/hosting/sessions/mission1.env', 'ps4/hosting/sessions/orbit.env',
                     'ps4/hosting/sessions/tower.env', 'macos/mission1.env', 'tools/launcher/Start-D1Session.ps1'):
            self.assertIn(want, paths)
        first = parse(found[0][2])
        for path, n, spec in found:
            self.assertEqual(parse(spec), first, f'{path}:{n} differs from {found[0][0]}:{found[0][1]}')
        self.assertIn(0x16, first)

    def test_the_list_matches_the_owned_content(self):
        root = os.environ.get('D1_ROOT')
        packages = os.environ.get('D1_PACKAGES') or (
            str(Path(root, 'd1preservation-main', 'dumps', 'later-56578-CUSA00219', 'CUSA00219', 'packages')) if root else None)
        tiger = os.environ.get('D1_TIGER') or (str(Path(root, 'third-party', 'Blam-Network_tiger')) if root else None)
        if not (packages and tiger and Path(packages).is_dir() and Path(tiger).is_dir()):
            self.skipTest('owned 56578 packages or the tiger build absent (set D1_ROOT, or D1_PACKAGES and D1_TIGER)')
        node = os.environ.get('D1_NODE', 'node')
        with tempfile.TemporaryDirectory() as tmp:
            script = Path(tmp) / 'derive.mjs'
            script.write_text(DERIVE, encoding='utf-8')
            r = subprocess.run([node, str(script), str(WORLDS), packages, tiger], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr[-2000:])
        derived = {}
        for kind, tags in json.loads(r.stdout.strip().splitlines()[-1]).items():
            self.assertLessEqual(len(tags), 1, f'kind {int(kind):#x} has several B tags: {tags}')
            if tags:
                derived[int(kind)] = int(tags[0], 16)
        self.assertTrue(derived, 'no kinds read from the content')
        for path, n, spec in copies():
            self.assertEqual(parse(spec), derived, f'{path}:{n} differs from the content')


if __name__ == '__main__':
    unittest.main()
