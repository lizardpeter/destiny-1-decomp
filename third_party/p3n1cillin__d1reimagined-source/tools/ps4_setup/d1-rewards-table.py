#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""d1-rewards-table.py - fill ps4/fixtures/56578/progression/activity-rewards.tsv for every activity that names XP.

    python -I d1-rewards-table.py [--check]

Reads only committed files (no private input):
  * ps4/d1-server/crates/d1-responder/data/social/activities.tsv: per activity index, its hash, level and
    completion flag's kind and sub, taken from the client's own unlock-flag table (d1-social-tables.py);
  * ps4/d1-server/crates/d1-responder/src/rewards/tables/activities.tsv: the manifest's reward list per hash;
  * ps4/fixtures/56578/progression/progression-curves.tsv: the character_level and character_prestige steps.
Rows 164 and 165 (hand-sourced, with their notes) are kept verbatim; every other row below the header is
regenerated. --check exits 1 when the committed file differs from what this would write.

A row is written for every activity whose reward list names "Experience" or "XP Bonus", and for the scripted story
missions and strikes in SCRIPTED whatever their list names.
Sourced: `subs` = the activity's own completion flag, kind 3, sub N set to 2 (flag row/sub from the client's table);
`-` when it has none. Stand-in status: `xp` is no sourced per-activity value (see stand_in_xp).
"""
import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(os.path.dirname(HERE))
OUT = os.path.join(REPO, 'ps4', 'fixtures', '56578', 'progression', 'activity-rewards.tsv')
ACTS = os.path.join(REPO, 'ps4', 'd1-server', 'crates', 'd1-responder', 'data', 'social', 'activities.tsv')
CURVES = os.path.join(REPO, 'ps4', 'fixtures', '56578', 'progression', 'progression-curves.tsv')
MANIFEST = os.path.join(REPO, 'ps4', 'd1-server', 'crates', 'd1-responder', 'src', 'rewards', 'tables', 'activities.tsv')
XP_ITEMS = {'3006793116', '1315532320'}  # the manifest's pseudo rewards "Experience" and "XP Bonus"

KEEP = (164, 165)
# 56578 story missions and vanilla strikes that have scripts (by activity index, from activities.txt).
SCRIPTED = [166, 168, 170, 172, 207, 214, 216, 220, 223, 241,   # Earth
              174, 176, 180,                                       # Moon
              184, 193, 218,                                       # Venus
              196, 200, 202, 204,                                  # Mars
              78, 82, 83, 84, 85]                                  # strikes
HEADER_END = 'activity\tname\t'


def tsv(path):
    return [l.rstrip('\n').split('\t') for l in open(path, encoding='utf-8') if l.strip() and not l.startswith('#')]


def curve(name):
    for r in tsv(CURVES)[1:]:
        if r[1] == name:
            return [int(x) for x in r[5].split(',')]
    sys.exit(f'no curve {name}')


def xp_hashes():
    """Activity hashes whose manifest reward list (column 6, HASH:VALUE,...) names XP."""
    return {int(r[0]) for r in tsv(MANIFEST)
            if len(r) > 5 and XP_ITEMS & {p.split(':')[0] for p in r[5].split(',')}}


# Measured in live captures of the older build (51539), for activity level 40 and above only; not per-activity values.
# Strike: 625 with the completion + 500 on leaving; the 1125 total seen in five captured strikes (The Summoning Pits,
# The Undying Mind, Echo Chamber, The Sunless Cell, Fallen S.A.B.E.R.); seven strikes paid the 625, The Devils' Lair
# paid 1187 once.
# Story: 500 + 500, seen for two (The Dark Within, Fist of Crota); others paid 500 to 3000 with no rule found.
MEASURED_XP = {'Strike': 1125, 'Story': 1000}


def stand_in_xp(level, type_name, levels, prestige):
    """XP an activity pays. The manifest names the reward with value 0 (no amount) and the client holds none: the
    original servers computed it.

    Level 40 and above, Strike or Story: MEASURED_XP, our one value per type from what was measured. Everything else (quests and
    Prison of Elders, which paid 500 to 6750 with no rule in the captures; every level below 40, where no
    captured player was) is a stand-in: one character level's XP at the activity's level (curve step L = XP from
    level L to L+1; 40 and above, one character_prestige step), the rule A Guardian Rises' 900 follows.
    """
    if level >= 40 and type_name in MEASURED_XP:
        return MEASURED_XP[type_name]
    return levels[level] if level < len(levels) else prestige[0]


def build():
    text = open(OUT, encoding='utf-8').read().splitlines()
    head = []
    for line in text:
        if line.startswith(HEADER_END):
            head.append(line)
            break
        head.append(line)
    kept = {int(l.split('\t')[0]): l for l in text if l and not l.startswith('#') and l.split('\t')[0].isdigit()
            and int(l.split('\t')[0]) in KEEP}
    acts = {int(r[0]): r for r in tsv(ACTS)[1:]}
    levels, prestige = curve('character_level'), curve('character_prestige')
    rows = [kept[a] for a in KEEP]
    named = xp_hashes()
    wanted = set(SCRIPTED) | {a for a, r in acts.items() if int(r[1], 16) in named}
    for a in sorted(wanted - set(KEEP)):
        r = acts[a]
        level, row, kind, sub, name = int(r[2]), int(r[6]), int(r[7]), int(r[8]), r[12]
        own = kind == 3 and sub >= 0
        flag = f'own completion flag (row {row})' if own else 'no completion flag'
        measured = level >= 40 and r[11] in MEASURED_XP
        src = f'{flag}; xp ' + (f'one value for every {r[11].lower()} at level 40+, ours from amounts measured on the older build' if measured
                                else f'stand-in: one level at activity level {level}')
        rows.append('\t'.join([str(a), name, f'{sub}=2' if own else '-', str(stand_in_xp(level, r[11], levels, prestige)),
                               '-', '-', '-', 'stand-in', src]))
    return '\n'.join(head + rows) + '\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    new = build()
    old = open(OUT, encoding='utf-8', newline='').read().replace('\r\n', '\n')
    if a.check:
        sys.exit(0 if new == old else 1)
    with open(OUT, 'w', encoding='utf-8', newline='\n') as f:
        f.write(new)
    print(f'wrote {OUT}')


if __name__ == '__main__':
    main()
