# SPDX-License-Identifier: GPL-2.0-or-later
"""A recording: one tester's mission run as player data (playtrace.txt) plus game data (the phase
timeline from the VPS activity-host log), built from a tester report. Standard library only.

A recording is a folder:
  playtrace.txt   the client's d1-playtrace v1 file, byte for byte
  phases.tsv      utc <TAB> phase <TAB> name <TAB> region      (from "script bridge: ... phase N" lines)
  meta.json       activity, activity_id, world, build, set_id, trace_start_utc, trace_id, duration_s,
                  phases_reached   (no tester key, install id, contact or hardware)

Reports are untrusted: archive members are only read into memory, never extracted by name, with a size
cap; `..`, absolute names, links and anything but the two log files / playtrace.txt are ignored.
"""
import datetime
import hashlib
import json
import os
import re
import sys
import tarfile
import zipfile
from typing import Dict, Iterator, List, Optional

from . import routes

TRACE_CAP = routes.MEMBER_CAP
LOG_CAP = 256 * 1024 * 1024
REPORT_BUDGET = 768 * 1024 * 1024   # bytes read from one report's archives, all members together
LOG_NAMES = ('activity-host.log', 'set.log')
ANSI = re.compile(r'\x1b\[[0-9;]*m')
PHASE = re.compile(r'^(\d{4}-\d\d-\d\dT[\d:.]+Z)\s.*script bridge: (\S+) mission phase (\d+) "([^"]*)" '
                   r'\(region (?:None|Some\((\d+)\))\)')
WORLD = re.compile(r'world "([^"]+)" is a ')
ACTIVITY_ID = re.compile(r'\bactivity (\d+): (\S+)')
UTC = re.compile(r'^(\d{4})-(\d\d)-(\d\d)T(\d\d):(\d\d):(\d\d)(?:\.(\d+))?Z$')


class RecordingError(Exception):
    pass


def parse_utc(text: str) -> float:
    """Seconds since the epoch for 2026-12-12T15:15:47.719Z."""
    m = UTC.match(text.strip())
    if not m:
        raise ValueError('bad UTC time %r' % text)
    y, mo, d, h, mi, s = (int(m.group(i)) for i in range(1, 7))
    frac = float('0.' + m.group(7)) if m.group(7) else 0.0
    return datetime.datetime(y, mo, d, h, mi, s, tzinfo=datetime.timezone.utc).timestamp() + frac


def _read_capped(f, cap: int) -> bytes:
    data = f.read(cap + 1)
    if len(data) > cap:
        raise RecordingError('archive member over the size cap')
    return data


def _clean_name(name: str) -> bool:
    n = name.replace('\\', '/')
    return not (n.startswith('/') or re.match(r'^[A-Za-z]:', n) or '..' in n.split('/'))


def parse_phases(log_text: str) -> List[dict]:
    out = []
    for raw in log_text.splitlines():
        m = PHASE.match(ANSI.sub('', raw))
        if m:
            out.append({'utc': m.group(1), 'activity': m.group(2), 'phase': int(m.group(3)),
                        'name': m.group(4), 'region': m.group(5) or ''})
    return out


def trace_window(data: bytes):
    """(start_utc text, duration_s, build) from a trace's header and last readable t, else None."""
    head = data[:4096].decode('utf-8-sig', 'replace').splitlines()
    if not head or head[0].split()[:2] != ['#', 'd1-playtrace']:
        return None
    hdr = {}
    for ln in head:
        if ln.startswith('# '):
            k, _, v = ln[2:].partition(' ')
            hdr[k] = v.strip()
    if 'start_utc' not in hdr:
        return None
    last = 0
    for ln in reversed(data[-8192:].decode('utf-8', 'replace').splitlines()[1:]):
        p = ln.split()
        if len(p) > 2 and p[0] in ('S', 'E') and p[1].isdigit():
            last = int(p[1])
            break
    return hdr['start_utc'], last / 1000.0, hdr.get('build', '')


class Budget:
    """Total bytes one report may make us read (traces and logs together), as harvest's budget does."""

    def __init__(self, total: int):
        self.left = total

    def take(self, n: int) -> bool:
        if n > self.left:
            return False
        self.left -= n
        return True


def _client_traces(zip_paths: List[str], budget: Budget) -> Iterator[bytes]:
    """Each safe playtrace.txt member of the zips, one at a time, until the budget is spent."""
    for zp in zip_paths:
        try:
            with zipfile.ZipFile(zp) as zf:
                for info in zf.infolist():
                    if not routes._safe_member(info) or info.file_size > TRACE_CAP or not budget.take(info.file_size):
                        continue
                    with zf.open(info) as f:
                        data = _read_capped(f, min(TRACE_CAP, info.file_size + 1024))
                    budget.left -= max(0, len(data) - info.file_size)    # the header size can lie
                    yield data
        except (zipfile.BadZipFile, OSError, RuntimeError, RecordingError):
            continue


MAX_TAR_MEMBERS = 20000


def _server_logs(tar_path: str, set_id: Optional[str], budget: Budget) -> Dict[str, Dict[str, str]]:
    """{set dir: {log name: text}} for the activity-host.log and set.log files in the tar. When the
    tar has the report's relay_session directory only that one is read; otherwise every set's logs
    are read (until the budget is spent) and the caller picks by the trace window."""
    cand: Dict[str, list] = {}
    found: Dict[str, Dict[str, str]] = {}
    try:
        with tarfile.open(tar_path, 'r:*') as tf:
            for n, m in enumerate(tf):
                if n > MAX_TAR_MEMBERS:
                    break
                if m.isreg() and not budget.take(m.size):    # reading past a member costs as much as its size
                    break
                if not m.isreg() or not _clean_name(m.name) or m.size > LOG_CAP:
                    continue
                parts = m.name.replace('\\', '/').strip('/').split('/')
                if parts[-1] in LOG_NAMES and len(parts) >= 2:
                    cand.setdefault(parts[-2], []).append((parts[-1], m))
            sets = [set_id] if set_id in cand else sorted(cand)
            for sid in sets:
                for name, m in cand[sid]:
                    f = tf.extractfile(m)
                    if f is not None:
                        found.setdefault(sid, {})[name] = _read_capped(f, m.size + 1024).decode('utf-8', 'replace')
    except (tarfile.TarError, OSError, EOFError, RecordingError) as e:
        raise RecordingError('server logs unreadable: %s' % e)
    return found


def _find_inputs(src: str):
    """(client zips, server tar or None, meta dict) for a report dir or a client zip."""
    meta: dict = {}
    if os.path.isdir(src):
        mp = os.path.join(src, 'meta.json')
        fdir = os.path.join(src, 'files') if os.path.isdir(os.path.join(src, 'files')) else src
        if os.path.isfile(mp):
            try:
                with open(mp, encoding='utf-8') as f:
                    meta = json.load(f).get('meta') or {}
            except (OSError, ValueError, AttributeError):
                meta = {}
    elif os.path.isfile(src):
        fdir = os.path.dirname(os.path.abspath(src))
    else:
        raise RecordingError('no such report: %s' % src)
    names = sorted(os.listdir(fdir))
    zips = [os.path.join(fdir, n) for n in names if n.lower().endswith('.zip')]
    if os.path.isfile(src):
        zips = [src]
    tars = [os.path.join(fdir, n) for n in names if n.lower().endswith(('.tar.gz', '.tgz', '.tar'))]
    return zips, (tars[0] if tars else None), meta


INCIDENT = re.compile(r'^(\d{4}-\d\d-\d\dT[\d:.]+Z)\s.*state: incident \d+ reported by the client')
IN_WORLD_EVENT = re.compile(rb'^E (\d+) state activity:in_world', re.M)
CLOCK_BOUND_S = 300.0
CLOCK_WARN_S = 2.0


def clock_offset(data: bytes, t0: float, log_text: str, phases: List[dict]):
    """(offset seconds or None, anchor) of the server clock ahead of the client's: the
    "incident N reported by the client" line nearest to the trace's first activity:in_world state
    (searched only within +-300 s of that unshifted instant), against that state's client time. It
    must come after the last phase-0 line of this trace's activity (the latest one starting no more
    than 30 s after the in_world state), never an earlier activity's. The phase-0 line itself is not
    the anchor: the host starts the script while the client is still loading the slice set.
    `phases` is every phase line of the set."""
    m = IN_WORLD_EVENT.search(data)
    if not m:
        return None, 'none'
    client = t0 + int(m.group(1)) / 1000.0
    zeros = [parse_utc(p['utc']) for p in phases if p['phase'] == 0 and parse_utc(p['utc']) <= client + 30.0]
    if not zeros:
        return None, 'none'
    start = max(zeros)
    best = None
    for raw in log_text.splitlines():
        im = INCIDENT.match(ANSI.sub('', raw))
        if im:
            u = parse_utc(im.group(1))
            if u >= start and abs(u - client) <= CLOCK_BOUND_S and (best is None or abs(u - client) < abs(best - client)):
                best = u
    if best is None:
        return None, 'none'
    return best - client, 'incident'


def build_recording(src: str, out: str, budget_bytes: int = REPORT_BUDGET) -> dict:
    """Build the recording folder `out` from a report dir or client zip. Returns its meta dict.
    Raises RecordingError when there is no playtrace or no phase timeline in the trace's time."""
    zips, tar, rmeta = _find_inputs(src)
    if not zips:
        raise RecordingError('no client zip')
    if not tar:
        raise RecordingError('no server logs')
    budget = Budget(budget_bytes)
    set_id = rmeta.get('relay_session') if isinstance(rmeta.get('relay_session'), str) else None
    logs = _server_logs(tar, set_id, budget)
    if not logs:
        raise RecordingError('no activity-host.log for set %s' % (set_id or '(any)'))
    parsed = {sid: parse_phases(files.get('activity-host.log', '')) for sid, files in logs.items()}
    best = None     # (phases in window, trace bytes, window, set dir, in-window phases, offset, anchor)
    seen = 0
    for data in _client_traces(zips, budget):
        seen += 1
        win = trace_window(data)
        if not win:
            continue
        t0 = parse_utc(win[0])
        for sid, ph in parsed.items():
            near = [p for p in ph if t0 - CLOCK_BOUND_S <= parse_utc(p['utc']) <= t0 + win[1] + CLOCK_BOUND_S]
            off, anchor = clock_offset(data, t0, logs[sid].get('activity-host.log', ''), ph)
            inside = [p for p in near if 0 <= parse_utc(p['utc']) - (off or 0.0) - t0 <= win[1]]
            if inside and (best is None or len(inside) > len(best[4])):
                best = (len(inside), data, win, sid, inside, off, anchor)
    if not seen:
        raise RecordingError('no playtrace')
    if best is None:
        raise RecordingError('no phase timeline inside a trace window')
    _n, data, win, sid, inside, off, anchor = best
    files = logs[sid]
    ah = ANSI.sub('', files.get('activity-host.log', ''))
    wm = WORLD.search(ah)
    am = ACTIVITY_ID.search(files.get('set.log', ''))
    meta = {'activity': inside[0]['activity'], 'activity_id': int(am.group(1)) if am else None,
            'world': wm.group(1) if wm else None, 'build': win[2], 'set_id': sid,
            'trace_start_utc': win[0], 'trace_id': hashlib.sha256(data).hexdigest()[:routes.HASH_LEN],
            'duration_s': round(win[1], 1), 'phases_reached': len({p['phase'] for p in inside}),
            'clock_offset_s': None if off is None else round(off, 3), 'clock_anchor': anchor}
    if off is not None and abs(off) > CLOCK_WARN_S:
        meta['clock_warning'] = 'server clock differs from the client by %.1f s' % off
        print('playtrace: %s: %s' % (sid, meta['clock_warning']), file=sys.stderr)
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'playtrace.txt'), 'wb') as f:
        f.write(data)
    with open(os.path.join(out, 'phases.tsv'), 'w', encoding='utf-8', newline='\n') as f:
        f.write('utc\tphase\tname\tregion\n')
        for p in inside:
            f.write('%s\t%d\t%s\t%s\n' % (p['utc'], p['phase'], p['name'], p['region']))
    with open(os.path.join(out, 'meta.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(meta, f, indent=2)
        f.write('\n')
    return meta


def load_recording(folder: str):
    """(trace path, phases [{t_ms, phase, name, region}], meta) from a recording folder. Phase times
    are mapped onto the trace clock with the trace header's start_utc and meta's clock_offset_s."""
    meta_p, ph_p, tr_p = (os.path.join(folder, n) for n in ('meta.json', 'phases.tsv', 'playtrace.txt'))
    for p in (meta_p, ph_p, tr_p):
        if not os.path.isfile(p):
            raise RecordingError('not a recording (missing %s)' % os.path.basename(p))
    with open(meta_p, encoding='utf-8') as f:
        meta = json.load(f)
    t0 = parse_utc(meta['trace_start_utc']) + (meta.get('clock_offset_s') or 0.0)
    phases = []
    with open(ph_p, encoding='utf-8') as f:
        next(f, None)
        for ln in f:
            c = ln.rstrip('\n').split('\t')
            if len(c) < 4:
                continue
            phases.append({'t_ms': int(round((parse_utc(c[0]) - t0) * 1000)), 'phase': int(c[1]),
                           'name': c[2], 'region': int(c[3]) if c[3] else None})
    phases.sort(key=lambda p: p['t_ms'])
    return tr_p, phases, meta


def build_all(auto_dir: str, out: str, activity: Optional[str] = None, limit: Optional[int] = None) -> dict:
    """A recording per report in auto_dir (R-*/ with meta.json + files/) that has a playtrace and a
    phase timeline, at out/<report id>/, and out/index.json. Existing recordings are rebuilt."""
    index, skipped = [], []
    for rid in sorted(os.listdir(auto_dir)):
        d = os.path.join(auto_dir, rid)
        if not routes.REPORT_ID.match(rid) or not os.path.isdir(d):
            continue
        if limit is not None and len(index) >= limit:
            break
        dest = os.path.join(out, rid)
        try:
            meta = build_recording(d, dest)
        except Exception as e:      # one bad report is logged and skipped, never the batch
            skipped.append({'report': rid, 'why': '%s: %s' % (type(e).__name__, e)})
            print('playtrace: skipped %s: %s: %s' % (rid, type(e).__name__, e), file=sys.stderr)
            continue
        if activity is not None and activity not in (str(meta['activity_id']), meta['activity']):
            _rm_tree(dest)
            continue
        index.append(dict(meta, report=rid))
    os.makedirs(out, exist_ok=True)
    with open(os.path.join(out, 'index.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump({'recordings': index, 'skipped': len(skipped)}, f, indent=2)
        f.write('\n')
    return {'recordings': index, 'skipped': skipped}


def _rm_tree(d: str):
    for n in ('playtrace.txt', 'phases.tsv', 'meta.json'):
        p = os.path.join(d, n)
        if os.path.isfile(p):
            os.unlink(p)
    try:
        os.rmdir(d)
    except OSError:
        pass
