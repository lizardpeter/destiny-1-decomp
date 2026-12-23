# SPDX-License-Identifier: GPL-2.0-or-later
"""The teacher (BOT-DESIGN.md layer 2).

Watches every bot all the time and scores it for what the strike is doing now, steps in when one is stuck, and writes
down every star and mark, so after a run we can see which bot did best in each phase and where the others went wrong.

  travel  (nothing the script waits on and the bot is not fighting): progress ALONG your path (metres, brain.route_s()).
          Every TRAVEL_WIN s the bot that got furthest gets a star. A bot that is pushing forward but gains under
          STUCK_M along your path in STUCK_S s, while the squad still has somewhere to go, gets a mark and help:
            1. 'the path is right here': it walks to its place on your path (or the next point when it is on it)
            2. still stuck: it backs off 3 points along your path, then tries again
            3. still stuck: it is put back on your path at its OWN place (never further on than it was: no progression).
               Bots may cheat; every put-back is logged with where it was, so a nav bug is never hidden.
               CB_TEACHER_PUTBACK=0 turns put-backs off.
  combat  (the script waits on squads, or the bot is fighting): damage dealt. Every COMBAT_WIN s the bot that dealt the
          most gets a star; a bot that dealt none for NODMG_S s with an enemy within 35 m gets a mark.
  fell    a bot more than FELL_M below every point of your path within 15 m for FELL_S s (under the map) is put back
          the same way.

Log: bodylab/teacher/teacher-<date-time>.csv (t, phase, kind, bot, event, why, x, y, z, route point, progress m), a
'TEACHER' line in the brain log every minute, and the class report at the end of the run (brain.run_team).
Mod only, never pushed: the log is made from your game (positions); keep it on this machine.
"""
import math
import os
import time

TRAVEL_WIN = 10.0     # s per travel scoring window
STAR_M = 6.0          # m along your path a travel star needs
STUCK_S = 8.0         # s of history the stuck test looks at
STUCK_M = 1.5         # m along your path under which a pushing bot is stuck
COMBAT_WIN = 15.0     # s per combat scoring window
NODMG_S = 20.0        # s with no damage dealt (enemy near) for a 'no damage' mark
ENEMY_NEAR_M = 35.0
HELP_S = 4.0          # s each piece of help lasts before the bot is judged again
LEVEL_RESET_S = 30.0  # help within this long of the last one goes up a level
PUTBACK_GAP_S = 30.0  # at most one put-back per bot in this long
FELL_M = 8.0
FELL_S = 3.0
REPORT_S = 60.0


class Teacher:
    def __init__(self, brain_mod, say, log_dir=None):
        self.B = brain_mod
        self.say = say
        self.t0 = time.time()
        self.bots = {}          # i -> live state
        self.cls = {}           # i -> tallies for the class report
        self.win = {}           # 'travel' / 'combat' -> (start t, {i: progress m at the start})
        self.last_tick = 0.0
        self.last_report = time.time()
        self.minute = {}        # tallies since the last report line
        self.putback = None     # run_team sets it: fn(bot, (x, y, z)) -> True when the body was moved
        self.putback_on = os.environ.get('CB_TEACHER_PUTBACK', '1') != '0'
        self.errors = 0
        self.f = None
        self.path = None
        try:
            d_ = log_dir or os.path.join(os.path.dirname(os.path.abspath(__file__)), 'teacher')
            os.makedirs(d_, exist_ok=True)
            self.path = os.path.join(d_, time.strftime('teacher-%Y%m%d-%H%M%S.csv'))
            self.f = open(self.path, 'w', encoding='utf-8')
            self.f.write('t,phase,kind,bot,event,why,x,y,z,route_k,progress_m\n')
            self.f.flush()
        except OSError:
            self.f = None

    # ---- tallies ---------------------------------------------------------------------------------------------------
    def tally(self, i):
        return self.cls.setdefault(i, {'star_travel': 0, 'star_combat': 0, 'mark_stuck': 0, 'mark_nodmg': 0,
                                       'fell': 0, 'help': 0, 'putbacks': 0, 'kills': 0, 'dmg': 0.0, 'm': 0.0})

    def bump(self, i, key, n=1):
        self.tally(i)[key] += n
        m_ = self.minute.setdefault(key, {})
        m_[i] = m_.get(i, 0) + n

    def log(self, now, phase, kind, i, event, why, me, k):
        if self.f is None:
            return
        S = self.B.route_s()
        prog_ = S[k] if k is not None and 0 <= k < len(S) else ''
        x_, y_, z_ = (me[:3] if me is not None else ('', '', ''))
        try:
            why_ = str(why).replace(',', ';').replace('\n', ' ')
            self.f.write(f'{now - self.t0:.1f},{"" if phase is None else phase},{kind},{i},{event},{why_},'
                         f'{x_ if x_ == "" else round(x_, 1)},{y_ if y_ == "" else round(y_, 1)},'
                         f'{z_ if z_ == "" else round(z_, 1)},{"" if k is None else k},'
                         f'{prog_ if prog_ == "" else round(prog_, 1)}\n')
            self.f.flush()
        except (OSError, ValueError):
            pass

    # ---- hooks from run_team ---------------------------------------------------------------------------------------
    def on_damage(self, i, dmg, now):
        if i is None or not dmg or dmg <= 0:
            return
        st_ = self.state(i)
        st_['dmg'].append((now, float(dmg)))
        del st_['dmg'][:-200]
        self.tally(i)['dmg'] += float(dmg)

    def on_kill(self, i, now):
        if i is not None:
            self.bump(i, 'kills')

    def state(self, i):
        return self.bots.setdefault(i, {'s': [], 'dmg': [], 'kind': 'travel', 'k': None, 'me': None, 'level': 0,
                                        'help_t': -99.0, 'goal_until': 0.0, 'putback_t': -99.0, 'below_t': None,
                                        'combat_t': None})

    # ---- every brain step (cheap: does its work twice a second) -----------------------------------------------------
    def tick(self, brains, poses, now):
        B = self.B
        if not B.STRIKE_ROUTE or now - self.last_tick < 0.5:
            return
        self.last_tick = now
        S = B.route_s()
        waiting_ = bool(B.script_waiting())
        phase_ = B.current_phase()
        for b in brains:
            st_ = self.state(b.i)
            me = poses.get(b.i)
            if me is None:
                st_['s'], st_['below_t'], st_['combat_t'] = [], None, None
                continue
            k = b.route_track(me)
            B.route_front_update(b, k, me)
            s_ = S[k] if 0 <= k < len(S) else 0.0
            if st_['s'] and s_ > st_['s'][-1][1]:
                self.tally(b.i)['m'] += s_ - st_['s'][-1][1]
            st_['s'].append((now, s_))
            st_['s'] = [x_ for x_ in st_['s'] if now - x_[0] <= 30.0]
            st_['k'], st_['me'] = k, me
            kind_ = self.kind(b, waiting_)
            if kind_ != st_['kind']:
                st_['combat_t'] = now if kind_ == 'combat' else None
            st_['kind'] = kind_
            self.check_fell(b, st_, me, k, now, phase_)
            if kind_ == 'travel':
                self.check_stuck(b, st_, me, k, now, phase_)
        self.windows(brains, poses, now, phase_)
        if now - self.last_report >= REPORT_S:
            self.report_line(now)

    def kind(self, b, waiting):
        if waiting:
            return 'combat'
        if getattr(b, 'state', '') in ('fight', 'disengage', 'ambush', 'evade', 'reposition'):
            return 'combat'
        if getattr(b, 'target', None) is not None and (getattr(b, '_tgt_dist', None) or 99.0) < 40.0:
            return 'combat'
        return 'travel'

    def check_stuck(self, b, st, me, k, now, phase):
        B = self.B
        hist_ = [x_ for x_ in st['s'] if now - x_[0] <= STUCK_S]
        if len(hist_) < 3 or now - hist_[0][0] < STUCK_S - 1.0:
            return
        gain_ = hist_[-1][1] - hist_[0][1]
        lm_ = getattr(b, '_last_move', (0.0, 0.0))
        n_ = len(B.STRIKE_ROUTE)
        # pushing = told to move, not holding on purpose (a yield, the script's wait, a revive or a use) - and that for
        # the WHOLE window: a bot that stood in a yield for 6 s of the 8 is not stuck (routesim)
        pushing_ = (math.hypot(lm_[0], lm_[1]) > 0.5 and not getattr(b, 'route_hold', False)
                    and B.WAIT_FRONT[0] is None and not getattr(b, 'reviving', False) and B.USE_JOB.get('bot') != b.i
                    and now - getattr(b, 'yield_t', -99.0) > 1.0 and now - getattr(b, 'hazard_hold_t', -99.0) > 1.0)
        if not pushing_ or st.get('push_since') is None:
            st['push_since'] = now if pushing_ else None
        if gain_ >= STUCK_M:
            if now - st['help_t'] > LEVEL_RESET_S:
                st['level'] = 0
            return
        if not pushing_ or now - st['push_since'] < STUCK_S - 0.5 or k >= n_ - 2 or now < st['goal_until']:
            return
        st['level'] = st['level'] + 1 if now - st['help_t'] < LEVEL_RESET_S else 1
        st['help_t'] = now
        why_ = f'{gain_:.1f} m along your path in {STUCK_S:.0f} s while pushing'
        self.bump(b.i, 'mark_stuck')
        self.log(now, phase, 'travel', b.i, 'mark', 'stuck: ' + why_, me, k)
        self.help(b, st, me, k, now, phase, why_)

    def help(self, b, st, me, k, now, phase, why):
        R = self.B.STRIKE_ROUTE
        n_ = len(R)
        lvl_ = st['level']
        on_path_ = math.dist(me[:2], R[k][:2]) < 2.5 and abs(me[2] - R[k][2]) < 2.0
        if lvl_ <= 1:
            if on_path_:
                goal_, txt_, direct_ = R[min(k + 1, n_ - 1)], 'the path is right here: walk to its next point', True
            else:
                goal_, txt_, direct_ = R[k], 'the path is right here: back to your place on it', False
        elif lvl_ == 2:
            goal_, txt_, direct_ = R[max(0, k - 3)], 'back off 3 points along the path, then try again', True
        else:
            st['level'] = 0
            if self.do_putback(b, st, me, k, now, phase, 'stuck: ' + why):
                st['goal_until'] = now + HELP_S
                return
            goal_, txt_, direct_ = R[min(k + 1, n_ - 1)], 'no put-back: the nav planner to the next point', False
        b.teacher_goal = (tuple(goal_[:3]), now + HELP_S, direct_)
        b.nav_at, b.navt_at = 0.0, 0.0
        st['goal_until'] = now + HELP_S
        self.bump(b.i, 'help')
        self.log(now, phase, 'travel', b.i, 'help', f'level {lvl_}: {txt_}', me, k)

    def do_putback(self, b, st, me, k, now, phase, why):
        if not self.putback_on or self.putback is None or now - st['putback_t'] < PUTBACK_GAP_S:
            return False
        R = self.B.STRIKE_ROUTE
        spot_ = R[max(0, min(k, len(R) - 1))]       # its own place on your path: never further on than it was
        try:
            ok_ = bool(self.putback(b, tuple(spot_[:3])))
        except Exception:  # noqa: BLE001
            ok_ = False
        if ok_:
            st['putback_t'] = now
            st['s'] = []
            b.teacher_goal = None
            self.bump(b.i, 'putbacks')
            self.log(now, phase, st.get('kind', 'travel'), b.i, 'putback',
                     f'{why}; was at {[round(v, 1) for v in me[:3]]}', spot_, k)
        return ok_

    def check_fell(self, b, st, me, k, now, phase):
        R = self.B.STRIKE_ROUTE
        lo_, hi_ = max(0, k - 40), min(len(R), k + 41)
        zs_ = [R[q_][2] for q_ in range(lo_, hi_) if math.dist(me[:2], R[q_][:2]) < 15.0]
        if not zs_ or me[2] > min(zs_) - FELL_M:
            st['below_t'] = None
            return
        if st['below_t'] is None:
            st['below_t'] = now
            return
        if now - st['below_t'] < FELL_S:
            return
        st['below_t'] = None
        why_ = f'{min(zs_) - me[2]:.1f} m below every point of your path within 15 m (under the map?)'
        self.bump(b.i, 'fell')
        self.log(now, phase, st.get('kind', 'travel'), b.i, 'fell', why_, me, k)
        self.do_putback(b, st, me, k, now, phase, 'fell: ' + why_)

    def windows(self, brains, poses, now, phase):
        B = self.B
        ws_ = self.win.get('travel')
        if ws_ is None or now - ws_[0] >= TRAVEL_WIN:
            if ws_ is not None:
                gains_ = {}
                for i_, s0_ in ws_[1].items():
                    st_ = self.bots.get(i_)
                    if st_ and st_['s'] and st_['kind'] == 'travel' and poses.get(i_) is not None:
                        gains_[i_] = st_['s'][-1][1] - s0_
                if gains_:
                    best_ = max(gains_, key=gains_.get)
                    if gains_[best_] >= STAR_M:
                        self.bump(best_, 'star_travel')
                        st_ = self.bots[best_]
                        self.log(now, phase, 'travel', best_, 'star',
                                 f'led the way: +{gains_[best_]:.0f} m along your path in {TRAVEL_WIN:.0f} s',
                                 st_['me'], st_['k'])
            self.win['travel'] = (now, {i_: st_['s'][-1][1] for i_, st_ in self.bots.items() if st_['s']})
        wc_ = self.win.get('combat')
        if wc_ is None or now - wc_[0] >= COMBAT_WIN:
            if wc_ is not None:
                dm_ = {}
                for b in brains:
                    st_ = self.bots.get(b.i)
                    if st_:
                        dm_[b.i] = sum(x_[1] for x_ in st_['dmg'] if x_[0] >= wc_[0])
                if dm_:
                    best_ = max(dm_, key=dm_.get)
                    if dm_[best_] > 0:
                        self.bump(best_, 'star_combat')
                        st_ = self.bots[best_]
                        self.log(now, phase, 'combat', best_, 'star',
                                 f'most damage: {dm_[best_]:.0f} in {COMBAT_WIN:.0f} s', st_['me'], st_['k'])
                enemies_ = [e_['pos'] for e_ in B.ENEMIES.values() if e_.get('pos')]
                for b in brains:
                    st_ = self.bots.get(b.i)
                    me = poses.get(b.i)
                    if not st_ or me is None or st_['kind'] != 'combat' or st_['combat_t'] is None:
                        continue
                    last_ = max((x_[0] for x_ in st_['dmg']), default=-1e9)
                    if now - max(last_, st_['combat_t']) < NODMG_S:
                        continue
                    if not any(math.dist(me[:2], p_[:2]) < ENEMY_NEAR_M for p_ in enemies_):
                        continue
                    self.bump(b.i, 'mark_nodmg')
                    self.log(now, phase, 'combat', b.i, 'mark',
                             f'no damage for {now - max(last_, st_["combat_t"]):.0f} s with an enemy within '
                             f'{ENEMY_NEAR_M:.0f} m', me, st_['k'])
                    st_['combat_t'] = now           # once per NODMG_S, not every window
            self.win['combat'] = (now, {})

    # ---- reports ---------------------------------------------------------------------------------------------------
    def report_line(self, now):
        self.last_report = now
        m_ = self.minute
        self.minute = {}
        if not m_:
            return
        parts_ = [f'{k_} {dict(sorted(v_.items()))}' for k_, v_ in sorted(m_.items())]
        self.say(f'brains: TEACHER (last {REPORT_S:.0f} s): ' + '; '.join(parts_))

    def report(self):
        """The class report: one line per bot, then the best student of each kind (run_team prints it at the end)."""
        out_ = []
        if not self.cls:
            return ['brains: TEACHER: no bot was scored (no strike route, or no bot had a body)']
        for i_, t_ in sorted(self.cls.items()):
            out_.append(f'brains: TEACHER bot {i_}: {t_["m"]:.0f} m along your path, damage {t_["dmg"]:.0f}, '
                        f'kills {t_["kills"]}, stars travel {t_["star_travel"]} / combat {t_["star_combat"]}, '
                        f'marks stuck {t_["mark_stuck"]} / no damage {t_["mark_nodmg"]}, fell {t_["fell"]}, '
                        f'help {t_["help"]}, put back {t_["putbacks"]}')
        bt_ = max(self.cls, key=lambda i_: (self.cls[i_]['star_travel'], self.cls[i_]['m']))
        bc_ = max(self.cls, key=lambda i_: (self.cls[i_]['star_combat'], self.cls[i_]['dmg']))
        bt_s_ = f'bot {bt_}' if self.cls[bt_]['m'] > 0 else 'none (nobody moved on along your path)'
        bc_s_ = f'bot {bc_}' if self.cls[bc_]['dmg'] > 0 else 'none (no damage dealt)'
        out_.append(f'brains: TEACHER best student: travel {bt_s_}, combat {bc_s_}; log {self.path}')
        return out_

    def close(self):
        try:
            if self.f is not None:
                self.f.close()
        except OSError:
            pass
