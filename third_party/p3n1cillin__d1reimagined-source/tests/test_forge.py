# SPDX-License-Identifier: GPL-2.0-or-later
"""The Forge editor (lab/forge), offline: its samples, its folders and its server. No game, no emulator, no private input. Needs node and skips without it."""
import json
import os
from pathlib import Path
import shutil
import socket
import subprocess
import tempfile
import time
import unittest
import urllib.error
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
FORGE = ROOT / 'lab' / 'forge'
NODE = shutil.which('node')
TABLE = [line.split() for line in (ROOT / 'tests' / 'folder_states.txt').read_text().splitlines() if not line.startswith('#')]


def node(code, **env):
    r = subprocess.run([NODE, '--input-type=module', '-e', code], capture_output=True, encoding='utf-8', timeout=60, env={**os.environ, **env}, cwd=FORGE)
    if r.returncode:
        raise AssertionError(r.stderr)
    return json.loads(r.stdout.strip().splitlines()[-1])


@unittest.skipUnless(NODE, 'node is not installed')
class Offline(unittest.TestCase):
    def test_every_module_parses(self):
        for f in [FORGE / 'server.mjs', *(FORGE / 'lib').glob('*.mjs'), *(FORGE / 'web' / 'shared').glob('*.mjs')]:
            r = subprocess.run([NODE, '--check', str(f)], capture_output=True, text=True, timeout=60)
            self.assertEqual(r.returncode, 0, r.stderr)

    def test_the_samples_are_whole(self):
        found = node('''import { check } from "./web/shared/format.mjs"; import { readdirSync, readFileSync } from "node:fs";
const out = {}; for (const n of readdirSync("samples")) out[n] = check(JSON.parse(readFileSync("samples/" + n, "utf8"))).filter(x => x.level === "stop").map(x => x.text);
console.log(JSON.stringify(out));''')
        self.assertEqual(len(found), 5)
        self.assertEqual({k: v for k, v in found.items() if v}, {})

    def test_other_words_for_texts_of_the_game(self):
        """names.mjs against a made-up text table: two texts, one of them twice, one in two pieces, letters moved by 3."""
        found = node(r"""
import { EMPTY, BLOCK_MARK, list } from "./lib/pkg.mjs"; import { STRINGS, textAt } from "./lib/strings.mjs"; import { findTexts, putNames, search } from "./lib/names.mjs";
const texts = [["Old Name"], ["Another"], ["Old Name "], ["Hold ", " now"]], shift = 3, pieces = texts.flat(), letters = Buffer.concat(pieces.map(t => Buffer.from(t).map(b => b - shift)));
const parts = 0x60, charHead = parts + 0x20 * pieces.length + 0x10, defHead = (charHead + 16 + letters.length + 4 + 15) & ~15, d = Buffer.alloc(defHead + 16 + 16 * texts.length);
d.writeBigUInt64LE(BigInt(d.length), 0);
for (const [at, head, n, cls] of [[0x38, charHead, letters.length, 1], [0x48, defHead, texts.length, 2]]) { d.writeBigInt64LE(BigInt(n), at); d.writeBigInt64LE(BigInt(head - at - 8), at + 8); d.writeUInt32LE(BLOCK_MARK, head - 4); d.writeUInt32LE(n, head); d.writeUInt32LE(cls, head + 8); }
letters.copy(d, charHead + 16);
let k = 0, c = charHead + 16;
texts.forEach((t, i) => { const o = defHead + 16 + 16 * i; d.writeBigInt64LE(BigInt(parts + 0x20 * k - o), o); d.writeBigInt64LE(BigInt(t.length), o + 8);
  for (const x of t) { const p = parts + 0x20 * k++; d.writeBigInt64LE(BigInt(c - p - 8), p + 8); d.writeUInt16LE(x.length, p + 0x14); d.writeUInt16LE(x.length, p + 0x16); d.writeUInt16LE(shift, p + 0x18); c += x.length; } });
const box = Buffer.alloc(0x40); box.writeUInt32LE(0x80802001, 0x18);
const none = Buffer.alloc(0x40); none.writeUInt32LE(EMPTY, 0x18);
const tags = new Map([[0x80802000, box], [0x80802001, d], [0x80802002, none]]), set = { packages: { 1: { name: "ps4_a_0001_0.pkg" } }, tag: t => tags.get(t), info: t => ({ cls: STRINGS }), *ofClass() { yield 0x80802000; yield 0x80802002; } };
const map = findTexts(set), changed = new Map(), ch = { tag: t => changed.get(t) ?? tags.get(t), put: (t, b) => changed.set(t, b) };
const did = putNames(ch, [{ from: "Old Name", to: " A much longer new name " }, { from: "Not there", to: "x" }, { from: "Another", to: "" }], map), now = ch.tag(0x80802001), read = b => texts.map((_, i) => textAt(b, list(b, 0x48), i));
const again = (putNames(ch, [{ from: "Another", to: "Shrt" }], map), read(ch.tag(0x80802001)));
const taken = new Map([[0x80802001, now]]), kept = putNames({ tag: t => taken.get(t), put: () => { throw new Error("written over"); } }, [{ from: "Old Name", to: "Mine" }], map).places;
console.log(JSON.stringify({ texts: [...map.keys()], was: read(d), did, now: read(now), again, kept, hits: search(map, "name"), short: search(map, "n"), size: Number(now.readBigUInt64LE(0)) === now.length, fixed: findTexts({ ...set, packages: { 1: { name: "ps4_a_unp4_0.pkg" } } }).size }));""")
        self.assertEqual(found['texts'], ['Old Name', 'Another'], 'a text in pieces is left alone')
        self.assertEqual(found['was'], ['Old Name', 'Another', 'Old Name ', 'Hold  now'])
        self.assertEqual(found['did'], {'places': 2, 'missing': ['Not there']})
        self.assertEqual(found['now'], ['A much longer new name', 'Another', 'A much longer new name', 'Hold  now'])
        self.assertEqual(found['again'], ['A much longer new name', 'Shrt', 'A much longer new name', 'Hold  now'])
        self.assertEqual(found['kept'], 0, 'what the creation wrote there itself stays')
        self.assertEqual((found['hits'], found['short']), ([{'text': 'Old Name', 'places': 2}], []))
        self.assertEqual((found['size'], found['fixed']), (True, 0))

    def test_names_that_stand_in_the_way(self):
        found = node("""import { check, newCreation } from "./web/shared/format.mjs";
const c = newCreation("crucible", "w", { slice: 1, name: "A" }, "T"); const with_ = names => check({ ...c, names }).filter(x => x.level === "stop").length;
console.log(JSON.stringify([[], [{ from: "a", to: "Björn's Axe" }], [{ from: "a", to: "  " }], [{ from: "a", to: "剣" }], [{ from: "a", to: "x".repeat(121) }]].map(with_)));""")
        self.assertEqual(found, [0, 0, 1, 1, 1])

    def test_a_creation_cannot_name_a_folder_outside_forge(self):
        found = node("""import { playFolder } from "./lib/build.mjs";
console.log(JSON.stringify(["a-raid-x1", "../../..", "..", "a/b", "a\\\\b", "C:", "", null, ["a"]].map(id => { try { return Boolean(playFolder(id)); } catch { return false; } })));""")
        self.assertEqual(found, [True] + [False] * 8)

    @unittest.skipIf(os.name == 'nt', 'makes links')
    def test_the_data_folder_follows_the_table(self):
        with tempfile.TemporaryDirectory() as t:
            t = Path(t)
            (t / 'elsewhere').mkdir()
            cases = []
            for n, (old, new, used) in enumerate(TABLE):
                base = t / str(n)
                base.mkdir()
                for name, state in (('d1reimagined', old), ('ProjectTiger', new)):
                    p = base / name
                    if state == 'folder':
                        p.mkdir()
                    elif state == 'file':
                        p.write_text('')
                    elif state != 'absent':
                        p.symlink_to({'live': t / 'elsewhere', 'dead': t / 'gone', 'ours': base / 'ProjectTiger'}[state])
                cases.append([str(base), {'old': 'd1reimagined', 'new': 'ProjectTiger'}[used]])
            got = node(f'''import {{ userFolder }} from "./lib/project.mjs"; import {{ basename }} from "node:path";
console.log(JSON.stringify({json.dumps([c[0] for c in cases])}.map(b => basename(userFolder(b)))));''')
            self.assertEqual([(TABLE[i], g) for i, g in enumerate(got) if g != cases[i][1]], [])

    def test_the_server_shows_the_editor_to_this_pc_only(self):
        with socket.socket() as s:
            s.bind(('127.0.0.1', 0))
            port = s.getsockname()[1]
        with tempfile.TemporaryDirectory() as home:
            p = subprocess.Popen([NODE, 'server.mjs'], cwd=FORGE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                                 env={**os.environ, 'FORGE_PORT': str(port), 'FORGE_NO_BROWSER': '1', 'FORGE_HOME': home, 'FORGE_CREATIONS': home, 'D1_GAME': home})
            try:
                def get(path, **headers):
                    try:
                        with urllib.request.urlopen(urllib.request.Request(f'http://127.0.0.1:{port}{path}', headers=headers), timeout=10) as r:
                            return r.status, r.read()
                    except urllib.error.HTTPError as e:
                        return e.code, e.read()
                until = time.time() + 30
                while True:
                    try:
                        status, page = get('/')
                        break
                    except OSError:
                        if time.time() > until:
                            raise
                        time.sleep(0.2)
                self.assertEqual((status, b'js/main.js' in page), (200, True))
                self.assertEqual(get('/vendor/three.module.js')[0], 200)
                self.assertEqual(get('/vendor/TransformControls.js')[0], 200)
                self.assertEqual(len(json.loads(get('/api/creations')[1])), 5)
                self.assertEqual(get('/', Host='example.com')[0], 403)
                self.assertNotEqual(get('/../package.json')[0], 200)
                self.assertNotEqual(get('/..%2fpackage.json')[0], 200)
            finally:
                p.kill()
                p.wait()


if __name__ == '__main__':
    unittest.main()
