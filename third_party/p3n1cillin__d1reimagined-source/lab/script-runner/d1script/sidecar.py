# SPDX-License-Identifier: GPL-2.0-or-later
"""d1script sidecar: d1-activity-host's script sidecar (tools/script-host/PROTOCOL.md v1), our own runner.

    D1_AH_SCRIPTS_SIDECAR=node lab/script-runner/sidecar.mjs   (or python3 lab/script-runner/sidecar.py)
    D1_SCRIPTS_DIR=<folder of <world>/es/... folders>[;<more>]   D1_BUNDLES_DIR=<content exports>

JSON lines in on stdin, JSON lines out on stdout, a human log on stderr (and D1S_LOG=<file>)."""
import json
import os
import sys

from .runtime import Runtime


def main(observer_factory=None):
    dirs = [d for d in os.environ.get('D1_SCRIPTS_DIR', '').split(os.pathsep) if d]
    # D1_SCRIPTHOST_* (the launcher takes only D1_ knobs in a profile); the D1S_* spellings still work by hand
    env = lambda k: os.environ.get('D1_SCRIPTHOST_' + k) or os.environ.get('D1S_' + ('SCRIPTS_DIRS' if k == 'DIRS' else k), '')
    extra = [d for d in env('DIRS').split(os.pathsep) if d]
    logf = open(env('LOG'), 'a', encoding='utf-8') if env('LOG') else None

    def log(t):
        print(t, file=sys.stderr, flush=True)
        if logf:
            logf.write(t + '\n')
            logf.flush()

    def out(m):
        line = json.dumps(m, separators=(',', ':'))
        sys.stdout.write(line + '\n')
        sys.stdout.flush()
        if logf and m.get('type') not in ('tick_done',):
            logf.write('<- ' + line[:400] + '\n')
            logf.flush()

    rt = Runtime(out, log)
    observer = None
    for line in sys.stdin:
        line = line.strip()
        if not line:
            continue
        try:
            msg = json.loads(line)
        except ValueError:
            out({'type': 'error', 'text': f'not JSON: {line[:100]}', 'fatal': False})
            continue
        if logf and msg.get('type') != 'tick':
            logf.write('-> ' + line[:400] + '\n')
            logf.flush()
        try:
            # D1S_SCRIPTS_DIRS (our ported worlds) alone when set; D1S_WITH_BASE=1 adds D1_SCRIPTS_DIR after them.
            rt.handle(msg, (extra + dirs if env('WITH_BASE') == '1' else extra) if extra else dirs)
            if observer_factory and msg.get('type') == 'hello':
                observer = observer_factory(msg)
            if observer and msg.get('type') == 'tick':
                try:
                    observer.tick(rt)
                except Exception as exc:
                    log(f'Local mission helper disabled ({exc})')
                    observer = None
        except SystemExit:
            return
        except Exception as e:   # noqa: BLE001
            import traceback
            log(traceback.format_exc())
            out({'type': 'error', 'text': f'{type(e).__name__}: {e}', 'fatal': msg.get('type') in ('hello', 'start')})


if __name__ == '__main__':
    main()
