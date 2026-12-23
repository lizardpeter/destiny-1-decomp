# SPDX-License-Identifier: GPL-2.0-or-later
"""Shared by d1-activity-env and d1-orbit-env: where the script sidecar's inputs are, and how the [server] lines of
ps4/profiles/full-game.env are read. Exit codes of the overlays: 2 = the overlay is wrong or the release lacks
something it ships (always refuses the set); 4 = an input you bring is missing (node, the tiger checkout, the bundle
export): d1-set-run refuses the set, unless D1H_SCRIPTS_OPTIONAL=1 lets it start without the overlay."""
import fnmatch, os, re, sys

ROOT = os.environ.get('D1H_ROOT', '/srv/d1')
PRIVATE = os.environ.get('D1H_PRIVATE') or os.path.join(ROOT, 'private')
NODE = os.environ.get('D1H_NODE') or os.path.join(ROOT, 'node22', 'bin', 'node')
TIGER = os.environ.get('D1H_TIGER') or os.path.join(ROOT, 'third-party', 'tiger')
BUNDLES = os.environ.get('D1H_BUNDLES') or os.path.join(PRIVATE, 'bundles-56578-taskopts')
EXIT_MISSING_INPUT = 4


def die(who, msg, code=2):
    print(f'{who}: {msg}', file=sys.stderr)
    raise SystemExit(code)


def is_dev(tester):
    return any(fnmatch.fnmatchcase(tester, g) for g in os.environ.get('D1H_DEV_TESTERS', '').split())


def check_inputs(who, repo):
    """The inputs you bring (exit 4) and the release's own sidecar (exit 2)."""
    for need in (NODE, os.path.join(TIGER, 'packages', 'bullshcript', 'dist'), BUNDLES):
        if not os.path.exists(need):
            die(who, f'missing {need} (an input you bring; README.md, "Inputs you bring")', EXIT_MISSING_INPUT)
    sidecar = os.path.join(repo, 'tools', 'script-host', 'src', 'sidecar.mjs')
    if not os.path.exists(sidecar):
        die(who, f'missing {sidecar}')


def server_knobs(who, repo, names, take):
    """The `take`-matching KEY=VALUE lines of ps4/profiles/full-game.env's [server] section, ${NAME}s expanded."""
    out = {}
    profile = os.path.join(repo, 'ps4', 'profiles', 'full-game.env')
    section = None
    with open(profile, encoding='utf-8') as f:
        for n, raw in enumerate(f, 1):
            line = raw.strip()
            if line.startswith('['):
                section = line
                continue
            m = take.match(line)
            if section != '[server]' or not m:
                continue

            def sub(v):
                if v.group(1) not in names:
                    die(who, f'{profile}:{n}: unknown ${{{v.group(1)}}}')
                return names[v.group(1)]
            out[m[1]] = re.sub(r'\$\{([A-Z]+)\}', sub, m[2])
    if out.get('D1_AH_SCRIPTS') != '1' or 'D1_AH_SCRIPTS_SIDECAR' not in out:
        die(who, f'{profile}: no D1_AH_SCRIPTS=1 / D1_AH_SCRIPTS_SIDECAR in [server]')
    return out


def emit(who, out):
    for k, v in out.items():
        if re.search(r'[\x00-\x1f\x7f]', v):
            die(who, f'{k} has a control character')
        print(f'{k}={v}')
