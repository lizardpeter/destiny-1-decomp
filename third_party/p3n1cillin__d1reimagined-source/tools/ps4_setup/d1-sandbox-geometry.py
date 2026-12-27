# SPDX-License-Identifier: GPL-2.0-or-later
"""d1-sandbox-geometry - a world's real level geometry (build 56578) as one GLB, from the user's own packages.

    d1-sandbox-geometry.py WORLD [WORLD ...] [--out DIR] [--packages DIR] [--limit BYTES]

Writes OUT/<world>.glb beside the sandbox's map: the baked static pieces and terrain of the world's bubbles, one node per
area (set_<slice set>, area_0 for what several share), metres, z up under a root node that turns it to glTF's y up, one
flat colour per material. Sky, water effects, decals, characters and placed objects are not in it. The output is game
data: OUT must be outside the repository. The work is the d1-world-geometry binary (ps4/d1-server, crate d1-pkg, whose
src/world.rs says where the tag layouts come from); this names the bubbles to read (world_bubbles of d1-sandbox-map.py).

Locations: D1_NAV_PACKAGES (packages) and D1_OODLE_DIR (the folder holding oo2core_3_win64.dll, on Linux
liblinoodle3.so), as for d1-navmesh.py; D1_SANDBOX_MAPS (--out); D1_SERVER_BIN (folder of prebuilt binaries, else cargo
builds it).
"""
import argparse
import importlib.util
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import d1paths  # noqa: E402

spec = importlib.util.spec_from_file_location('d1_sandbox_map_for_geometry', HERE / 'd1-sandbox-map.py')
sandbox_map = importlib.util.module_from_spec(spec)
spec.loader.exec_module(sandbox_map)


def bubbles(world):
    """['<static world hash>:<bubble>:<lowest slice set>'] of a world."""
    found = sandbox_map.world_bubbles(world, d1paths.REPO / 'ps4' / 'fixtures' / '56578' / 'worlds')
    return [f'0x{w:08x}:{b}:{min(sets)}' for w, in_world in sorted(found.items()) for b, sets in sorted(in_world.items())]


def command():
    """The binary (D1_SERVER_BIN, a release's server folder), or the cargo line that builds and runs it."""
    name = 'd1-world-geometry' + ('.exe' if os.name == 'nt' else '')
    if d1paths.is_set('server_bin'):
        return [str(d1paths.server_bin() / name)]
    if not shutil.which('cargo'):
        raise SystemExit('d1-sandbox-geometry: needs Rust (cargo), or D1_SERVER_BIN with d1-world-geometry')
    return ['cargo', 'run', '--release', '--quiet', '--manifest-path', str(d1paths.REPO / 'ps4' / 'd1-server' / 'Cargo.toml'),
            '-p', 'd1-pkg', '--bin', 'd1-world-geometry', '--']


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('worlds', nargs='+', help='world names, e.g. strike_vampire')
    ap.add_argument('--out', help='output folder (D1_SANDBOX_MAPS, default: where the sandbox looks)')
    ap.add_argument('--packages', help='packages folder (D1_NAV_PACKAGES)')
    ap.add_argument('--limit', type=int, help='largest file in bytes (default 60 000 000)')
    a = ap.parse_args(argv)
    out = Path(a.out or os.environ.get('D1_SANDBOX_MAPS') or sandbox_map.default_maps()).resolve()
    repo = d1paths.REPO.resolve()
    if out == repo or repo in out.parents:
        raise SystemExit(f'd1-sandbox-geometry: refusing to write inside the repository ({out}): the geometry is game data')
    packages = str(sandbox_map.nav.packages_dir(a.packages))
    node = os.environ.get('D1_NODE') or shutil.which('node')
    if not node:
        raise SystemExit('d1-sandbox-geometry: node not found (set D1_NODE)')
    unpacker = str(d1paths.REPO / 'tools' / 'script-host' / 'tools' / 'unpack.mjs')
    for world in a.worlds:
        found = bubbles(world) if re.fullmatch(r'[A-Za-z0-9_-]+', world) else []
        if not found:
            raise SystemExit(f'd1-sandbox-geometry: {world!r}: not in slice-sets.tsv')
        part = out / (world + '.glb.part')            # a run that is cut off leaves no half level behind
        args = command() + ['--node', node, '--unpacker', unpacker, '--out', str(part)]
        args += [x for folder in packages.split(os.pathsep) for x in ('--packages', folder)]
        args += [x for spec_ in found for x in ('--bubble', spec_)]
        walk = out / (world + '.map.json')
        if walk.is_file():
            args += ['--near', str(walk)]
        if a.limit:
            args += ['--limit', str(a.limit)]
        if subprocess.run(args).returncode:
            raise SystemExit(f'd1-sandbox-geometry: {world}: the geometry could not be read')
        os.replace(part, out / (world + '.glb'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
