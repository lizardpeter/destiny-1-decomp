# SPDX-License-Identifier: GPL-2.0-or-later
"""recording and replay (dry run) on a synthetic report built here: no real trace or log is in the repository."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).parents[1]
sys.path.insert(0, str(ROOT))

from tests.test_playtrace import HEADER, S   # noqa: E402
from tools.playtrace import cli, recording, replay   # noqa: E402

CROSS, SQUARE, R2, L1, R1, L3 = 0x4000, 0x8000, 0x200, 0x400, 0x800, 0x2
START = '2026-12-10T11:20:23'       # the header's start_utc is HEADER's .417Z


def synthetic_trace(in_world_ms=0) -> str:
    lines = list(HEADER) + ['E 0 start'] + (['E 0 state activity:in_world'] if not in_world_ms else [])
    for t in range(0, 30000, 100):
        if in_world_ms and t == in_world_ms:
            lines.append('E %d state activity:in_world' % t)
        x, yaw, btn = t / 1000.0, '1.5000', 0
        if 5000 <= t < 5300:
            btn = CROSS
        if 7000 <= t < 7800:
            btn = SQUARE
        if 8000 <= t < 9000:
            btn = R2
        if 10000 <= t < 10200:
            btn = L1 | R1
        if 3000 <= t < 3400:
            btn = L3
        if t == 20000:
            lines.append('E 20000 teleport 500 0 5')
        if t >= 20000:
            x += 480.0
        lines.append(S(t, (x, 0.0, 5.0), yaw=yaw, btn=btn))
    lines.append('E 30000 stop clean')
    return '\n'.join(lines) + '\n'


AH = ('\x1b[2m2026-12-10T11:20:25.417Z\x1b[0m INFO d1_activity_host::script_bridge: ⭐ script bridge: act_x mission phase 0 "first" (region None)\n'
      '2026-12-10T11:20:35.417Z INFO d1_activity_host::script_bridge: ⭐ script bridge: act_x mission phase 1 "second" (region Some(88))\n'
      '2026-12-10T11:20:23.000Z INFO d1_activity_host: ⭐⭐ world "pvp_x" is a MEASURED scenario record\n'
      '2026-12-10T11:25:00.000Z INFO d1_activity_host::script_bridge: ⭐ script bridge: act_x mission phase 2 "late" (region None)\n')


def make_report(root: Path, rid='R-TEST0001', trace=None, phases=True, set_dir='SET1', ah=None, extra=(), first=()) -> Path:
    d = root / rid
    (d / 'files').mkdir(parents=True)
    (d / 'meta.json').write_text(json.dumps({'id': rid, 'meta': {'relay_session': set_dir, 'tester': 'private-key'}}))
    if trace is not False:
        with zipfile.ZipFile(d / 'files' / 'client.zip', 'w') as z:
            z.writestr('run/play-1/playtrace.txt', trace or synthetic_trace())
            z.writestr('../evil/playtrace.txt', 'x')
            z.writestr('report.txt', 'not a trace')
    with tarfile.open(d / 'files' / 'server-logs.tar.gz', 'w:gz') as t:
        for name, size in first:
            ti = tarfile.TarInfo(name)
            ti.size = size
            t.addfile(ti, io.BytesIO(b'\0' * size))
        for name, text in (('activity-host.log', (ah or AH) if phases else 'nothing\n'), ('set.log', 'x start\nx activity 180: act_x\n')):
            data = text.encode()
            ti = tarfile.TarInfo('%s/%s' % (set_dir, name))
            ti.size = len(data)
            t.addfile(ti, io.BytesIO(data))
        for name, size in extra:
            ti = tarfile.TarInfo(name)
            ti.size = size
            t.addfile(ti, io.BytesIO(b'\0' * size))
        link = tarfile.TarInfo('%s/activity-host.log' % 'OTHER')
        link.type, link.linkname = tarfile.SYMTYPE, '/etc/passwd'
        t.addfile(link)
    return d


def run(*argv):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        rc = cli.main(list(argv))
    return rc, out.getvalue()


class Base(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.tmp = Path(self._tmp.name)


class Recording(Base):
    def test_build(self):
        d = make_report(self.tmp)
        out = self.tmp / 'rec'
        rc, text = run('recording', str(d), '--out', str(out))
        self.assertEqual(rc, 0)
        meta = json.loads((out / 'meta.json').read_text())
        self.assertEqual((meta['activity'], meta['world'], meta['set_id'], meta['activity_id']), ('act_x', 'pvp_x', 'SET1', 180))
        self.assertEqual(meta['trace_start_utc'], '2026-12-10T11:20:23.417Z')
        self.assertEqual(meta['phases_reached'], 2)         # the 11:25 phase is after the trace ended
        self.assertNotIn('private-key', json.dumps(meta))
        rows = (out / 'phases.tsv').read_text().splitlines()
        self.assertEqual(rows[0], 'utc\tphase\tname\tregion')
        self.assertEqual(rows[2].split('\t')[1:], ['1', 'second', '88'])
        self.assertEqual((out / 'playtrace.txt').read_text(), synthetic_trace())

    def test_from_client_zip(self):
        d = make_report(self.tmp)
        rc, _ = run('recording', str(d / 'files' / 'client.zip'), '--out', str(self.tmp / 'rec'))
        self.assertEqual(rc, 0)

    def test_no_phase_timeline(self):
        d = make_report(self.tmp, phases=False)
        with self.assertRaises(recording.RecordingError):
            recording.build_recording(str(d), str(self.tmp / 'rec'))

    def test_no_trace(self):
        d = make_report(self.tmp, trace=False)
        with self.assertRaises(recording.RecordingError):
            recording.build_recording(str(d), str(self.tmp / 'rec'))

    def test_recordings_index(self):
        auto = self.tmp / 'auto'
        make_report(auto, 'R-AAAA0001')
        make_report(auto, 'R-AAAA0002', phases=False)
        make_report(auto, 'R-AAAA0003', trace=False)
        rc, text = run('recordings', str(auto), '--out', str(self.tmp / 'out'))
        self.assertEqual(rc, 0)
        self.assertIn('R-AAAA0001', text)
        self.assertIn('recordings 1  skipped 2', text)
        self.assertTrue((self.tmp / 'out' / 'R-AAAA0001' / 'phases.tsv').is_file())
        self.assertFalse((self.tmp / 'out' / 'R-AAAA0002').exists())
        rc, text = run('recordings', str(auto), '--out', str(self.tmp / 'out2'), '--activity', '999')
        self.assertIn('recordings 0', text)
        rc, text = run('recordings', str(auto), '--out', str(self.tmp / 'out3'), '--activity', '180', '--limit', '1')
        self.assertIn('recordings 1', text)


class Plan(Base):
    def setUp(self):
        super().setUp()
        self.rec = self.tmp / 'rec'
        recording.build_recording(str(make_report(self.tmp)), str(self.rec))

    def plan(self, **kw):
        return replay.build_plan(str(self.rec), **kw)

    def test_segments_and_routes(self):
        p = self.plan()
        self.assertEqual([g['phase'] for g in p['segments']], [0, 1])
        g0, g1 = p['segments']
        # phase 0 starts 2.0 s after the trace's start_utc and lasts 10 s; phase 1 runs to the end
        self.assertEqual((g0['t_from_ms'], g0['t_to_ms']), (2000, 12000))
        self.assertEqual(g1['t_from_ms'], 12000)
        self.assertEqual(len(g0['routes']), 1)
        self.assertEqual(g0['routes'][0]['points'][0], [2.0, 0.0, 5.0])
        # the teleport at 20 s splits phase 1's route in two
        self.assertEqual(len(g1['routes']), 2)

    def test_actions(self):
        g0 = self.plan()['segments'][0]
        by = {a['name']: a for a in g0['actions']}
        self.assertEqual(set(by), {'sprint', 'jump', 'interact', 'super'})
        self.assertEqual(by['jump']['t_offset_ms'], 3000)
        self.assertEqual(by['jump']['hold_ms'], 300)
        self.assertEqual(by['jump']['yaw'], 1.5)
        self.assertEqual(by['jump']['x'], 5.0)
        self.assertEqual(by['sprint']['hold_ms'], 400)
        self.assertEqual(by['interact']['hold_ms'], 800)

    def test_square_tap_or_hold(self):
        a = {x['name'] for x in self.plan()['segments'][0]['actions']}
        self.assertIn('interact', a)        # held 800 ms >= HOLD_MS
        self.assertNotIn('reload', a)

    def test_combat_window(self):
        g0 = self.plan()['segments'][0]
        self.assertEqual(len(g0['combat']), 1)
        c = g0['combat'][0]
        self.assertEqual((c['t_offset_ms'], c['mode'], c['fire'], c['aim']), (6000, 'open-loop replay', True, False))
        self.assertEqual(c['duration_ms'], 900)
        self.assertEqual(c['raw'][0][:2], [0, R2])

    def test_super_not_grenade_and_melee(self):
        names = [a['name'] for a in self.plan()['segments'][0]['actions']]
        self.assertEqual(names.count('super'), 1)
        self.assertNotIn('grenade', names)
        self.assertNotIn('melee', names)

    def test_from_phase(self):
        self.assertEqual([g['phase'] for g in self.plan(from_phase=1)['segments']], [1])

    def test_dry_run_lines(self):
        rc, text = run('replay', str(self.rec), '--dry-run')
        self.assertEqual(rc, 0)
        lines = [json.loads(x) for x in text.splitlines()]
        self.assertEqual(lines[0]['type'], 'plan')
        kinds = [x['type'] for x in lines]
        self.assertEqual(kinds.count('segment'), 2)
        self.assertEqual(kinds.count('route'), 3)
        self.assertEqual(kinds.count('combat'), 1)
        self.assertNotIn('raw', [x for x in lines if x['type'] == 'combat'][0])
        rc, text = run('replay', str(self.rec), '--dry-run', '--raw')
        self.assertIn('raw', [json.loads(x) for x in text.splitlines() if '"type": "combat"' in x][0])
        rc, text = run('replay', str(self.rec), '--dry-run', '--from-phase', '1')
        self.assertEqual([json.loads(x)['phase'] for x in text.splitlines() if '"type": "segment"' in x], [1])


class Unreadable(Base):
    def test_phase_without_positions_has_no_route_and_no_stale_spot(self):
        lines = list(HEADER) + ['E 0 state activity:in_world']
        for t in range(0, 30000, 100):
            pos = (t / 1000.0, 0.0, 5.0) if t < 12000 else None
            lines.append(S(t, pos, btn=R2 if 15000 <= t < 16000 else (CROSS if 20000 <= t < 20200 else 0)))
        (self.tmp / 'trace').write_text('\n'.join(lines) + '\n')
        rec = self.tmp / 'rec'
        rec.mkdir()
        (rec / 'playtrace.txt').write_text((self.tmp / 'trace').read_text())
        (rec / 'phases.tsv').write_text('utc\tphase\tname\tregion\n2026-12-10T11:20:25.417Z\t0\ta\t\n2026-12-10T11:20:35.417Z\t1\tb\t88\n')
        (rec / 'meta.json').write_text(json.dumps({'trace_start_utc': '2026-12-10T11:20:23.417Z'}))
        g1 = replay.build_plan(str(rec))['segments'][1]
        self.assertEqual((g1['routes'], g1['readable_samples']), ([], 0))
        self.assertEqual(g1['actions'], [])                    # no spot to do the jump at
        self.assertEqual(len(g1['combat']), 1)                 # combat has none either, and says so
        self.assertIsNone(g1['combat'][0]['x'])
        line = [json.loads(x) for x in replay.plan_lines(replay.build_plan(str(rec)))][3]
        self.assertIn('note', line)


class KeyMap(unittest.TestCase):
    def test_pc_map_posts_sprint_crouch_fire_aim(self):
        k = replay.KEYS['pc']
        self.assertEqual((k['sprint'], k['crouch'], k['fire'], k['aim']),
                         ('LShiftKey', 'LControlKey', 'MouseLeft', 'MouseRight'))


INCIDENT_AT = '2026-12-10T11:20:27.017Z'    # the trace's in_world state is at t=3 s = 11:20:26.417Z: +0.6 s


def ah_with_incident(utc=INCIDENT_AT):
    return AH + '%s INFO d1_activity_host::state: incident 566 reported by the client\n' % utc


class Hardening(Base):
    def test_only_the_relay_session_set_is_read(self):
        d = make_report(self.tmp, extra=[('OTHER/activity-host.log', 1 << 20), ('THIRD/set.log', 1 << 20)])
        b = recording.Budget(10 << 20)
        logs = recording._server_logs(str(d / 'files' / 'server-logs.tar.gz'), 'SET1', b)
        self.assertEqual(list(logs), ['SET1'])

    def test_many_large_members_stop_at_the_budget(self):
        extra = [('S%02d/activity-host.log' % i, 1 << 20) for i in range(40)]
        d = make_report(self.tmp, set_dir='NOSUCH', extra=extra)
        b = recording.Budget(3 << 20)
        logs = recording._server_logs(str(d / 'files' / 'server-logs.tar.gz'), 'MISSING', b)
        self.assertLessEqual(sum(len(t) for f in logs.values() for t in f.values()), 3 << 20)
        self.assertGreaterEqual(b.left, 0)
        with self.assertRaises(recording.RecordingError):      # budget spent before the logs: no recording
            recording.build_recording(str(d), str(self.tmp / 'rec'), budget_bytes=100)

    def test_skipped_large_members_use_up_the_budget_before_a_matching_log(self):
        d = make_report(self.tmp, first=[('JUNK/big%d.bin' % i, 1 << 20) for i in range(5)])
        b = recording.Budget(3 << 20)
        self.assertEqual(recording._server_logs(str(d / 'files' / 'server-logs.tar.gz'), 'SET1', b), {})
        self.assertGreaterEqual(b.left, 0)
        with self.assertRaises(recording.RecordingError):
            recording.build_recording(str(d), str(self.tmp / 'rec'), budget_bytes=3 << 20)

    def test_a_bad_report_does_not_stop_the_batch(self):
        auto = self.tmp / 'auto'
        make_report(auto, 'R-AAAA0001')
        bad = make_report(auto, 'R-AAAA0002')
        (bad / 'files' / 'server-logs.tar.gz').write_bytes(b'not a tar at all')
        make_report(auto, 'R-AAAA0003')
        res = recording.build_all(str(auto), str(self.tmp / 'out'))
        self.assertEqual([r['report'] for r in res['recordings']], ['R-AAAA0001', 'R-AAAA0003'])
        self.assertEqual([x['report'] for x in res['skipped']], ['R-AAAA0002'])


class Clock(Base):
    def build(self, ah):
        # the client is in the world 3 s after the trace starts, after the host started phase 0
        out = self.tmp / 'rec'
        return recording.build_recording(str(make_report(self.tmp, ah=ah, trace=synthetic_trace(3000))), str(out)), out

    def test_offset_from_the_first_incident(self):
        meta, out = self.build(ah_with_incident())
        self.assertEqual((meta['clock_offset_s'], meta['clock_anchor']), (0.6, 'incident'))
        self.assertNotIn('clock_warning', meta)
        _, ph, _ = recording.load_recording(str(out))
        self.assertEqual(ph[0]['t_ms'], 1400)     # 11:20:25.417 - 0.6 s - 11:20:23.417

    def test_no_anchor_means_no_offset(self):
        meta, _ = self.build(None)
        self.assertEqual((meta['clock_offset_s'], meta['clock_anchor']), (None, 'none'))

    def test_a_big_skew_warns_and_an_absurd_one_is_ignored(self):
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            meta, _ = self.build(ah_with_incident('2026-12-10T11:20:31.417Z'))
        self.assertEqual(meta['clock_offset_s'], 5.0)
        self.assertIn('clock_warning', meta)
        self.assertIn('5.0 s', err.getvalue())

    def test_an_incident_far_from_in_world_is_not_an_anchor(self):
        meta, _ = self.build(ah_with_incident('2026-12-10T11:40:00.000Z'))
        self.assertEqual((meta['clock_offset_s'], meta['clock_anchor']), (None, 'none'))

    def test_an_earlier_activity_in_the_same_set_is_not_the_anchor(self):
        earlier = ('2026-12-10T11:18:00.000Z INFO d1_activity_host::script_bridge: \u2b50 script bridge: act_a mission phase 0 "a0" (region None)\n'
                   '2026-12-10T11:18:03.000Z INFO d1_activity_host::state: incident 99 reported by the client\n'
                   '2026-12-10T11:18:30.000Z INFO d1_activity_host::script_bridge: \u2b50 script bridge: act_a mission phase 1 "a1" (region None)\n')
        meta, out = self.build(earlier + ah_with_incident())
        self.assertEqual((meta['clock_offset_s'], meta['activity']), (0.6, 'act_x'))
        self.assertNotIn('act_a', (out / 'phases.tsv').read_text())

    def test_phases_and_activity_come_from_the_trace_window(self):
        meta, out = self.build(None)
        text = (out / 'phases.tsv').read_text()
        self.assertNotIn('late', text)
        self.assertEqual(len(text.splitlines()), 3)


class HeldButtons(Base):
    def setUp(self):
        super().setUp()
        lines = list(HEADER) + ['E 0 state activity:in_world']
        for t in range(0, 30000, 100):
            btn = CROSS if 11800 <= t < 12200 else (L3 if 3000 <= t < 6000 else 0)
            lines.append(S(t, (t / 1000.0, 0.0, 5.0), yaw='1.5000', btn=btn))
        self.rec = self.tmp / 'rec'
        recording.build_recording(str(make_report(self.tmp, trace='\n'.join(lines) + '\n')), str(self.rec))

    def test_a_hold_across_the_phase_boundary_is_one_press(self):
        g0, g1 = replay.build_plan(str(self.rec))['segments']
        j0 = [a for a in g0['actions'] if a['name'] == 'jump']
        j1 = [a for a in g1['actions'] if a['name'] == 'jump']
        self.assertEqual(len(j0), 1)
        self.assertTrue(j0[0].get('continues'))
        self.assertNotIn('continuation', j0[0])
        self.assertEqual(len(j1), 1)
        self.assertTrue(j1[0].get('continuation'))
        self.assertEqual((j1[0]['t_ms'], j1[0]['hold_ms']), (12000, 200))

    def test_sprint_is_a_walk_state_not_a_blocking_press(self):
        g0 = replay.build_plan(str(self.rec))['segments'][0]
        spans = replay.walk_spans(g0['actions'])
        self.assertEqual(spans, [('sprint', 3000, 6000)])
        self.assertEqual(replay.chunk_states(spans, 3000, 6000), ['sprint'])
        self.assertEqual(replay.chunk_states(spans, 2000, 12000), [])        # a third of the leg
        self.assertEqual(replay.chunk_states(spans, 7000, 9000), [])

    def test_live_applies_sprint_to_legs_and_releases_on_interrupt(self):
        calls = []

        class Fake:
            def __init__(self, opts):
                pass

            def wait_for(self, *a):
                return True

            def walk(self, pts, states=()):
                calls.append(('walk', len(pts), tuple(states)))
                if len(calls) == 3:
                    raise KeyboardInterrupt

            def action(self, a):
                calls.append(('action', a['name']))

            def combat(self, c):
                calls.append(('combat',))

            def here(self):
                return None

            def release_all(self):
                calls.append(('release_all',))
        plan = {'segments': [{'phase': 0, 'name': 'p', 'actions': [
            {'name': 'sprint', 't_ms': 0, 'hold_ms': 4000, 'x': 1, 'y': 0, 'z': 0, 'yaw': 0, 'in_combat': False},
            {'name': 'jump', 't_ms': 2000, 'hold_ms': 100, 'x': 2, 'y': 0, 'z': 0, 'yaw': 0, 'in_combat': False}],
            'combat': [], 'routes': [{'points': [[0, 0, 0], [1, 0, 0], [2, 0, 0], [3, 0, 0]],
                                      'times_ms': [0, 1000, 2000, 4000], 't_from_ms': 0, 't_to_ms': 4000}]}]}
        with patch.object(replay, 'Live', Fake):
            self.assertEqual(replay.run_live(plan, {}), 130)
        self.assertEqual(calls[0], ('walk', 3, ('sprint',)))
        self.assertEqual(calls[1], ('action', 'jump'))
        self.assertEqual(calls[-1], ('release_all',))
        self.assertNotIn(('action', 'sprint'), calls)


class Continuations(unittest.TestCase):
    def test_a_hold_across_a_boundary_is_pressed_once(self):
        def act(name, t, hold, **kw):
            return dict(name=name, t_ms=t, hold_ms=hold, x=0, y=0, z=0, yaw=0, in_combat=False, **kw)
        plan = {'segments': [{'actions': [act('reload', 11800, 200, continues=True)]},
                             {'actions': [act('interact', 12000, 400, continuation=True)]}]}
        m = replay.merge_continuations(plan)
        self.assertEqual(m['segments'][0]['actions'][0]['hold_ms'], 600)
        self.assertTrue(m['segments'][1]['actions'][0]['merged'])
        self.assertEqual(plan['segments'][0]['actions'][0]['hold_ms'], 200)       # the plan is not changed
        pressed = []
        lv = object.__new__(replay.Live)
        lv.deadline, lv.keys, lv.o = None, replay.KEYS['pc'], {}
        lv.press = lambda name, ms: pressed.append((name, ms))
        lv.turn_to = lambda yaw: None
        for g in m['segments']:
            for a in g['actions']:
                lv.action(a)
        self.assertEqual(pressed, [('reload', 600)])

    def test_combat_holds_fire_and_aim_for_keyboard_testers_too(self):
        lv = object.__new__(replay.Live)
        events, lv.deadline, lv.keys, lv.o, lv.held = [], None, replay.KEYS['pc'], {}, []
        lv.hold = lambda k: events.append(('down', k)) or k
        lv.release = lambda h: events.append(('up', h))
        lv.w = type('W', (), {'pad': staticmethod(lambda *a, **k: None)})
        with patch.object(replay.time, 'sleep'):
            lv.combat({'duration_ms': 500, 'raw': [[0, 0, 128, 128, 128, 128, 0, 0, replay.ACT_FIRE | replay.ACT_AIM, 0, 0]]})
        self.assertEqual(events, [('down', 'MouseLeft'), ('down', 'MouseRight'), ('up', 'MouseLeft'), ('up', 'MouseRight')])


class Bits(unittest.TestCase):
    def test_layout_is_the_pad_mask(self):
        # OrbisPadButtonDataOffset in the fork's pad.h
        want = dict(L3=0x2, R3=0x4, OPTIONS=0x8, L2=0x100, R2=0x200, L1=0x400, R1=0x800,
                    TRIANGLE=0x1000, CIRCLE=0x2000, CROSS=0x4000, SQUARE=0x8000, TOUCHPAD=0x100000)
        for k, v in want.items():
            self.assertEqual(getattr(replay, k), v, k)


if __name__ == '__main__':
    unittest.main()
