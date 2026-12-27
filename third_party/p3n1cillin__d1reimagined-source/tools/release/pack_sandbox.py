#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
"""What the mission sandbox needs in a release folder beyond the repository snapshot: the one list for the Windows,
Linux and macOS packers.

    pack_sandbox.py STAGE [--tiger CHECKOUT] [--node PLATFORM=ARCHIVE ...]

--tiger: a built checkout of https://github.com/Blam-Network/tiger at TIGER_COMMIT; its poodle, gibbon and BullShcript
packages (and the one library they need) go to STAGE/third-party/Blam-Network_tiger, where the tools look. --node: the
official archive of the pinned Node for win-x64, linux-x64, darwin-x64 or darwin-arm64, checked against the SHA-256
here; only the node program and its LICENSE are kept. Prints every file written, one per line, relative to STAGE.
"""
import argparse
import hashlib
import shutil
import subprocess
import sys
import tarfile
import zipfile
from pathlib import Path

NODE_VERSION = '24.22.3'
# https://nodejs.org/dist/v24.22.3/SHASUMS256.txt: (archive, SHA-256, folder in STAGE)
NODE = {
    'win-x64': (f'node-v{NODE_VERSION}-win-x64.zip', 'e612af99f626ab415ea225af6bce5c971feb448cb5cae250bb1c3fa50c5f7d9f', 'bin/node'),
    'linux-x64': (f'node-v{NODE_VERSION}-linux-x64.tar.gz', '061ec3e3062115705b56b51fa9cc330ab50d34b6969387d4e4b1a50c6809acc2',
                  'bin/linux/node'),
    'darwin-x64': (f'node-v{NODE_VERSION}-darwin-x64.tar.gz', '977614af0504c81045e7fd85596dbca0e5f951b96681516dadafedcca8c447f7',
                   'bin/macos/node/x86_64'),
    'darwin-arm64': (f'node-v{NODE_VERSION}-darwin-arm64.tar.gz', 'ff6e17d4874b76d272212b908cc020d6e815fba5a6c7eaaa06add725840307fd',
                     'bin/macos/node/arm64'),
}
TIGER_COMMIT = '82c57cb482767e0ba07030e988b7bfaa6b1a4bd9'
TIGER = 'third-party/Blam-Network_tiger'
# Folders of a built tiger checkout the sandbox runs from. Type declarations and source maps stay behind.
TIGER_PARTS = [f'packages/{name}/{part}' for name in ('poodle', 'gibbon', 'bullshcript') for part in ('package.json', 'dist', 'dist-cjs')]
LIBRARIES = {'node_modules/@craftycodie/cstruct': 'node_modules/@craftycodie/cstruct',
             'node_modules/@blamnetwork/poodle/package.json': 'packages/poodle/package.json',
             'node_modules/@blamnetwork/poodle/dist': 'packages/poodle/dist',
             'node_modules/@blamnetwork/poodle/dist-cjs': 'packages/poodle/dist-cjs'}


def fail(message):
    raise SystemExit(f'pack_sandbox: {message}')


def copy(source, target):
    """The files of a file or folder, without declarations, maps and tests; returns what was written."""
    if not source.exists():
        fail(f'{source} is missing: build the tiger checkout first (npm ci; npm run build for poodle, gibbon, bullshcript)')
    written = []
    for path in [source] if source.is_file() else sorted(p for p in source.rglob('*') if p.is_file()):
        if path.name.endswith(('.d.ts', '.map', '.tsbuildinfo', '.test.js')):
            continue
        to = target if source.is_file() else target / path.relative_to(source)
        to.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(path, to)
        written.append(to)
    return written


def tiger(checkout, stage):
    if (checkout / '.git').exists():
        head = subprocess.run(['git', '-C', str(checkout), 'rev-parse', 'HEAD'], capture_output=True, text=True).stdout.strip()
        if head != TIGER_COMMIT:
            fail(f'the tiger checkout is at {head or "no commit"}, not {TIGER_COMMIT}')
    written = []
    for part in TIGER_PARTS:
        written += copy(checkout / part, stage / TIGER / part)
    for to, source in LIBRARIES.items():
        written += copy(checkout / source, stage / TIGER / to)
    return written


def node(platform, archive, stage):
    name, sha256, folder = NODE[platform]
    with open(archive, 'rb') as f:
        got = hashlib.sha256(f.read()).hexdigest()
    if got != sha256:
        fail(f'{archive}: SHA-256 {got} is not the pinned {name} ({sha256})')
    top = name.removesuffix('.zip').removesuffix('.tar.gz')
    program = 'node.exe' if name.endswith('.zip') else 'node'
    members = {f'{top}/{"node.exe" if program == "node.exe" else "bin/node"}': program, f'{top}/LICENSE': 'LICENSE'}
    out = stage / folder
    out.mkdir(parents=True, exist_ok=True)
    opened = zipfile.ZipFile(archive) if name.endswith('.zip') else tarfile.open(archive)
    with opened as a:
        for member, to in members.items():
            source = a.open(member) if isinstance(a, zipfile.ZipFile) else a.extractfile(member)
            with source, open(out / to, 'wb') as f:
                shutil.copyfileobj(source, f)
    (out / program).chmod(0o755)
    return [out / program, out / 'LICENSE']


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('stage', type=Path)
    ap.add_argument('--tiger', type=Path)
    ap.add_argument('--node', action='append', default=[], metavar='PLATFORM=ARCHIVE')
    a = ap.parse_args(argv)
    written = tiger(a.tiger, a.stage) if a.tiger else []
    for spec in a.node:
        platform, _, archive = spec.partition('=')
        if platform not in NODE or not archive:
            fail(f'--node wants one of {", ".join(NODE)}=<archive>, not {spec}')
        written += node(platform, Path(archive), a.stage)
    for path in written:
        print(path.relative_to(a.stage).as_posix())
    return 0


if __name__ == '__main__':
    sys.exit(main())
