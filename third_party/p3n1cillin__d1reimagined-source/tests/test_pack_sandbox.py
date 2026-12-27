# SPDX-License-Identifier: GPL-2.0-or-later
"""tools/release/pack_sandbox.py (made-up inputs), and the sandbox started from a release-shaped folder."""
import contextlib
import hashlib
import importlib.util
import io
import os
import shutil
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest import mock

REPO = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('pack_sandbox', REPO / 'tools' / 'release' / 'pack_sandbox.py')
pack = importlib.util.module_from_spec(spec)
spec.loader.exec_module(pack)


def run(*args):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        pack.main(list(map(str, args)))
    return out.getvalue().split()


def fake_tiger(folder):
    for part in [*pack.TIGER_PARTS, *pack.LIBRARIES.values()]:
        path = folder / part
        if path.name != 'package.json':
            (path / 'index.d.ts').parent.mkdir(parents=True, exist_ok=True)
            (path / 'index.d.ts').write_text('type')
            path = path / 'index.js'
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text('x')


class PackSandbox(unittest.TestCase):
    def test_the_packed_list_per_platform(self):
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            fake_tiger(tmp / 'tiger')
            archive = tmp / 'node.zip'
            with zipfile.ZipFile(archive, 'w') as z:
                top = f'node-v{pack.NODE_VERSION}-win-x64'
                z.writestr(f'{top}/node.exe', 'program')
                z.writestr(f'{top}/LICENSE', 'licence')
                z.writestr(f'{top}/npm', 'not wanted')
            pinned = (pack.NODE['win-x64'][0], hashlib.sha256(archive.read_bytes()).hexdigest(), 'bin/node')
            with mock.patch.dict(pack.NODE, {'win-x64': pinned}):
                files = run(tmp / 'stage', '--tiger', tmp / 'tiger', '--node', f'win-x64={archive}')
            self.assertEqual([f for f in files if f.startswith('bin/')], ['bin/node/node.exe', 'bin/node/LICENSE'])
            tiger = 'third-party/Blam-Network_tiger'
            self.assertIn(f'{tiger}/packages/bullshcript/dist/index.js', files)
            self.assertIn(f'{tiger}/node_modules/@blamnetwork/poodle/dist-cjs/index.js', files)
            self.assertFalse([f for f in files if f.endswith('.d.ts')])
            self.assertEqual(sorted(files), sorted(p.relative_to(tmp / 'stage').as_posix()
                                                   for p in (tmp / 'stage').rglob('*') if p.is_file()))
            for platform in pack.NODE:       # every platform is checked against its own pin
                with self.assertRaises(SystemExit):
                    run(tmp / 'other', '--node', f'{platform}={archive}')

    def test_the_packed_folder_runs_a_world_without_anything_installed(self):
        checkout = os.environ.get('D1_TIGER_DIR') or str(REPO.parent / 'third-party' / 'Blam-Network_tiger')
        node = os.environ.get('D1_NODE') or shutil.which('node')
        if not node or not (Path(checkout) / 'packages' / 'bullshcript' / 'dist').is_dir():
            self.skipTest('needs Node and a built tiger checkout (D1_TIGER_DIR)')
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp) / 'release'
            for folder in ('tools/script-host', 'tools/ps4_setup', 'ps4/scripts/56578', 'ps4/fixtures/56578/worlds',
                           'ps4/fixtures/56578/scripts', 'ps4/profiles'):
                shutil.copytree(REPO / folder, stage / folder, ignore=shutil.ignore_patterns('test', '__pycache__'))
            run(stage, '--tiger', checkout)
            env = {k: v for k, v in os.environ.items() if k.upper() in ('SYSTEMROOT', 'SYSTEMDRIVE', 'TEMP', 'TMP')}
            env.update(PATH='', HOME=tmp, D1_SANDBOX_DATA=str(Path(tmp) / 'data'))
            r = subprocess.run([node, str(stage / 'tools' / 'script-host' / 'tools' / 'sandbox.mjs'),
                                '--world', 'strike_vampire', '--auto', '--limit', '30', '--json'],
                               env=env, capture_output=True, text=True, encoding='utf-8', timeout=300)
            self.assertEqual(r.returncode, 0, r.stderr[-1500:])
            self.assertIn('strike_vampire', r.stdout)


if __name__ == '__main__':
    unittest.main()
