# SPDX-License-Identifier: GPL-2.0-or-later
"""The swords that lie about or are in somebody's hands, as the game itself keeps them.
ADDRESS PROVENANCE: the classes and offsets here belong to build 56578.

A sword is a thing of the game's own (an entity) with a part that counts how long it lasts in the hand: 30 s of game time from the moment
it is taken; another part counts the 45 s it lies there. What it hangs on (transform +0x44) is whoever has it. The game counts in ticks,
600 to the second, and its second is longer than yours when the emulator is slow.

  c = Carry(game)       c.step(now)          looks through the game's things, a piece at a time (a whole look about once a second)
  c.looked              it has been through all of them once: what is not in the lists is not there
  c.swords              [{'thing', 'part', 'at', 'by': player | None (it lies there) | -1 (nobody of yours has it), 'left': s of game time}]
  c.others              the same for any other weapon that hangs on nothing (a relic); 'left' None

Reads only. Taking one is bodyops.BodyOps.take."""
import struct, time
import goto

IN_HAND = 0x80802B8F      # class of the part that counts while it is carried: +0x70 ticks left
ON_GROUND = 0x80802C02    # ... and while it lies there: +0x30 ticks left while +0x34 is 5
PICK_UP = 0x80802580      # any weapon's: what it is picked up by; +0x488 is 0 while somebody may
TICKS = 600.0             # to the second of the game
PARENT = 0x44             # transform entry: the thing it hangs on
AT = 0xE0
GONE_S = 1.2              # s it cannot be read before it counts as gone
ENTRIES = 0x2000


class Carry:
    def __init__(self, game, whole_s=1.0):
        self.g, self.p, self.base = game, game.p, game.base
        self.known, self.free = {}, {}        # thing -> {'hand': part, 'ground': [parts]}; thing -> part, of any other weapon that hung on nothing
        self.swords, self.others, self.i, self.raw, self.t0, self.found = [], [], 0, None, 0.0, {}
        self.whole_s, self.looked, self.misses = whole_s, False, 0

    # ---- looking -------------------------------------------------------------------------------------------------------
    def _things(self):
        return self.p.u(self.base + goto.TRANSFORM_BASE, 'Q'), self.p.u(self.base + goto.TRANSFORM_STRIDE, 'I')

    def _table(self):
        t = self.base + goto.OBJECT_TABLE
        entries, stride = self.p.u(t + 8, 'Q'), self.p.u(t + 0x10, 'I')
        if stride != 32 or not entries:
            raise OSError('object table layout changed')
        return entries, self.p.u(t + 0x28, 'i') & 0xFFFFFFFFFFFFFFFF

    def step(self, now=None, some=900):
        """Goes on looking (some: how many entries of the table at a time), then says how the known ones are now."""
        now = time.time() if now is None else now
        try:
            if self.raw is None:
                if now - self.t0 >= self.whole_s:
                    self.t0 = now
                    self.entries, self.mask = self._table()
                    self.raw, self.i, self.found = self.p.read(self.entries, ENTRIES * 32), 0, {}
                    self.tb, self.ts = self._things()
            else:
                self._look(min(ENTRIES, self.i + some))
                if self.i >= ENTRIES:
                    # (one look that misses it, or one read that fails, does not make it gone: whoever stood there to take it would turn away.
                    # What is known stays known until it cannot be read for GONE_S)
                    # A Guardian's own body has a part that counts as well, and hangs on nothing: every bot beside a Relic asked for
                    # itself. What can be taken has a part it is taken by.
                    for k, v in self.found.items():
                        if 'hand' in v and ('pick' in v or 'ground' in v):
                            self.known[k] = {'ok': now, **(self.known.get(k) or {}), **v}
                    self.raw, self.looked = None, True
                    self.free = {k: v['pick'] for k, v in self.found.items() if 'pick' in v and v.get('free') and 'hand' not in v and k not in self.known}
        except (OSError, struct.error):
            self.raw = None
        self._now(now)
        return self.swords

    def _look(self, end):
        raw, entries, mask, read = self.raw, self.entries, self.mask, self.p.read
        for i in range(self.i, end):
            q = struct.unpack_from('<Q', raw, i * 32 + 8)[0]
            if not q:
                continue
            o = (entries + i * 32 - (mask & q)) & 0xFFFFFFFFFFFFFFFF
            try:
                head = read(o + 0x10, 0x20)
            except OSError:
                continue
            c = struct.unpack_from('<I', head, 0)[0]
            if c != IN_HAND and c != ON_GROUND and c != PICK_UP:
                continue
            h, th = struct.unpack_from('<I', head, 0x14)[0], struct.unpack_from('<I', head, 0x1C)[0]
            if h & 0x1FFF != i or th in (0, 0xFFFFFFFF):
                continue
            alone = False
            if c == PICK_UP:                      # (every gun has one, and nearly all of them hang on somebody)
                try:
                    alone = self.p.u(self.tb + (th & 0x1FFF) * self.ts + PARENT, 'I') == 0xFFFFFFFF
                except OSError:
                    continue
            d = self.found.setdefault(th, {})
            if c == IN_HAND:
                d['hand'] = h
            elif c == PICK_UP:
                d['pick'], d['free'] = h, alone
            else:
                d.setdefault('ground', []).append(h)
        self.i = end

    # ---- how they are now ----------------------------------------------------------------------------------------------
    def _now(self, now):
        out, rest, p, base = [], [], self.p, self.base
        if self.known or self.free:
            try:
                tb, ts = self._things()
                who = self._players() if self.known else {}
            except (OSError, struct.error):
                return                                    # (as it was)
            for th, d in list(self.known.items()):
                if th in who:                             # (a Guardian himself)
                    continue
                try:
                    o = goto._object(p, base, d['hand'])
                    if p.u(o + 0x2C, 'I') != th or p.u(o + 0x10, 'I') != IN_HAND:
                        raise OSError('gone')
                    T = tb + (th & 0x1FFF) * ts
                    on = p.u(T + PARENT, 'I')
                    s = {'thing': th, 'part': d['hand'], 'at': struct.unpack('<3f', p.read(T + AT, 12)), 'by': None if on == 0xFFFFFFFF else who.get(on, -1)}
                    s['left'] = p.u(o + 0x70, 'I') / TICKS if on != 0xFFFFFFFF else self._ground(th, d)
                    d['ok'], d['was'] = now, s
                    out.append(s)
                except (OSError, struct.error):
                    self.misses += 1
                    if now - d.get('ok', now) > GONE_S:
                        self.known.pop(th, None)
                    elif d.get('was'):
                        out.append(d['was'])
            for th, h in list(self.free.items()):
                try:
                    o, T = goto._object(p, base, h), tb + (th & 0x1FFF) * ts
                    if p.u(o + 0x2C, 'I') != th or p.u(T + PARENT, 'I') != 0xFFFFFFFF:
                        raise OSError('gone')
                    rest.append({'thing': th, 'part': h, 'at': struct.unpack('<3f', p.read(T + AT, 12)), 'by': None, 'left': None})
                except (OSError, struct.error):
                    self.free.pop(th, None)
        self.swords, self.others = out, rest

    def on(self, thing):
        """In whose hands that thing is now: a player's number (0: you), -1 (it hangs on something else), None (it hangs on nothing). OSError: it cannot be read."""
        tb, ts = self._things()
        h = self.p.u(tb + (thing & 0x1FFF) * ts + PARENT, 'I')
        return None if h == 0xFFFFFFFF else self._players().get(h, -1)

    def _ground(self, th, d):
        for h in d.get('ground', ()):
            try:
                o = goto._object(self.p, self.base, h)
                left, on = struct.unpack('<II', self.p.read(o + 0x30, 8))
                if on == 5 and self.p.u(o + 0x2C, 'I') == th:
                    return left / TICKS
            except (OSError, struct.error):
                pass
        return None

    def _players(self):
        """{the thing of a player's unit: the player}"""
        import phantom
        p, out = self.p, {}
        r0 = phantom.player0(self.g)
        for i in range(12):
            try:
                uh = p.u(r0 + i * phantom.STRIDE + 0x644, 'I')
                if uh not in (0, 0xFFFFFFFF):
                    out[p.u(goto._object(p, self.base, uh) + 0x2C, 'I')] = i
            except (OSError, struct.error):
                pass
        return out



def of(game):
    """The one the brains keep for this game (made when it is first asked for)."""
    c = getattr(game, 'carry_', None)
    if c is None:
        c = game.carry_ = Carry(game)
    return c
