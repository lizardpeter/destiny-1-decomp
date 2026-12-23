# SPDX-License-Identifier: GPL-2.0-or-later
"""Port a world's script folder onto another world's content, by row names.

    py -3 -m d1script.port SRC_FOLDER SRC_EXPORT DST_EXPORT DST_ACTIVITY OUT_FOLDER

Many 56578 activities share content (Sepiks Perfected plays The Devils' Lair's map with the same squads, triggers
and objectives; a Heroic or Nightfall row names the same world): a script written for one runs on the other once
each source bundle is matched to the target bundle that shares the most row names. Writes OUT_FOLDER/<copy>, with
`@activity` set to DST_ACTIVITY and `bundles.map` (source bundle name -> target bundle hash) which the runner reads,
and port-report.md: the matches and every source row the target lacks (the runner treats those as absent)."""
import json
import re
import shutil
import sys
from pathlib import Path

from .interp import fnv1
from . import lang as L


def rows_by_bundle(path):
    d = json.loads(Path(path).read_text(encoding='utf-8'))
    return {b['bundle']: {r['name'] for r in b['rows'] if r.get('name')} for b in d['bundles']}


def main(src, src_export, dst_export, activity, out):
    src, out = Path(src), Path(out)
    A, B = rows_by_bundle(src_export), rows_by_bundle(dst_export)
    if out.exists():
        shutil.rmtree(out)
    shutil.copytree(src, out, ignore=shutil.ignore_patterns('README.md'))
    names = set()
    for p in out.rglob('*'):
        if p.suffix in ('.es', '.esp', '.esu'):
            t = p.read_text(encoding='utf-8')
            names |= set(re.findall(r'@activity_bundle\(\s*"([^"]+)"', t))
            t2 = re.sub(r'@activity\(\s*"[^"]+"\s*\)', f'@activity("{activity}")', t)
            if t2 != t:
                p.write_text(t2, encoding='utf-8')
    rep = [f'# Port of `{src.name}` onto `{activity}`', '', '| Source bundle | Rows | Target bundle | Rows | Shared names | Source rows the target lacks |', '|---|---|---|---|---|---|']
    lines = []
    for n in sorted(names):
        h = int(n, 16) if n.lower().startswith('0x') else fnv1(n)
        ra = A.get(h, set())
        best = max(B.items(), key=lambda kv: len(ra & kv[1])) if ra else (None, set())
        shared = len(ra & best[1])
        if best[0] is None or shared == 0:
            rep.append(f'| `{n}` | {len(ra)} | none | | 0 | all |')
            continue
        lines.append(f'{n} {best[0]:#010x}')
        missing = sorted(ra - best[1])
        rep.append(f'| `{n}` | {len(ra)} | `{best[0]:#010x}` | {len(best[1])} | {shared} | {len(missing)} |')
        if missing:
            rep.append('')
            rep.append(f'<details><summary>{n}: {len(missing)} rows absent in the target</summary>\n\n' + ', '.join(f'`{m}`' for m in missing[:400]) + '\n\n</details>\n')
    (out / 'bundles.map').write_text('# source bundle name -> target bundle hash (d1script.port)\n' + '\n'.join(lines) + '\n', encoding='utf-8')
    (out / 'port-report.md').write_text('\n'.join(rep) + '\n', encoding='utf-8')
    print('\n'.join(lines))


if __name__ == '__main__':
    main(*sys.argv[1:6])
