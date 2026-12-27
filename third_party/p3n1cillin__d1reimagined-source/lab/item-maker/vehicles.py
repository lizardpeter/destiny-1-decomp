# SPDX-License-Identifier: GPL-2.0-or-later
# ADDRESS PROVENANCE: every eboot address in this file is for build 56578 (the 01.33 eboot).
"""Another vehicle in place of your sparrow, for as long as the page runs: one the game has loaded where you are.

The server cannot do this: what it sends names a sparrow of the game, and the game takes the vehicle from that. So this changes one number in the
running game: the object that the Guardian's own record says to call (+0x1208; the game's 0x7420F0 makes a vehicle of it). The game does not ask
whether that object is there or fit to be called, it crashes; so both are looked up first, on every round, the way the game looks things up:
  * the object is loaded here (0x6DD90) and is a vehicle;
  * it has the part that 0x7420F0 writes into without a look (0x3090D0 with the class at 0x19B3FE8).
Dropships are vehicles to the game too, and come when they are called, but nobody can drive them. So only what is made much like the sparrow he wears is
offered: a sparrow, a dropship and a vehicle with a seat are lists of parts, and a dropship lacks more than a third of a sparrow's.
No code of the game is changed. The way into the game is the bots' guest.py (Windows, Linux, macOS; both clients).
"""
import json
import os
import struct
import sys
import threading
import time

import making

HERE = os.path.dirname(os.path.abspath(__file__))
POOLS, PLAYERS, PART = 0x1A238A0, 0x273EA80, 0x19B3FE8
OWN, CALLS = 0x2708, 0x1208                     # player: his own record; in it: the vehicle to call
OBJECT, MARK, VEHICLE = 0x80800734, bytes.fromhex('84018080'), 12     # the class of object definitions; before the mark, 6 bytes back: what kind of object
KIND_NAME = 0x9C                                # in a definition: what the vehicles of one sort share
FIRST, PAGES, NONE = 0x80800000, 0x800, 0xFFFFFFFF
# The sorts somebody has called and seen. Anything else is offered by its number.
NAMES = {0x821DA34C: 'Pike'}
ALIKE = 0.8                                     # how much of a sparrow's parts a vehicle has to have
SERVER = 'Not while you play on a server: another vehicle is for "This PC" only.'
NO_WAY = 'This copy has no way into the running game, so other vehicles are not possible with it.'


def way_in(app):
    """The bots' guest.py: beside this file, else in the project."""
    folder = os.path.join(app, 'lab', 'crucible-bots', 'bodylab')
    if not os.path.isfile(os.path.join(HERE, 'guest.py')) and folder not in sys.path:
        sys.path.append(folder)
    import guest
    return guest


class Game:
    """What this needs to know of the running game."""

    def __init__(self, p, base):
        self.p, self.base = p, base

    def page(self, handle):
        n = (handle >> 13) & (0x3FFF if handle >> 31 else 0x3FF)
        return self.p.u(self.p.u(self.base + POOLS, 'Q'), 'Q') + n * 64

    def find(self, handle):
        """Where a record or a loaded piece of content lies, or 0."""
        if handle in (0, NONE):
            return 0
        page = self.page(handle)
        start, stride, mask = self.p.u(page + 0x10, 'Q'), self.p.u(page + 0x30, 'I'), self.p.u(page + 0x34, 'i') & 0xFFFFFFFFFFFFFFFF
        if not start:
            return 0
        at = start + (handle & 0x1FFF) * stride
        return at - (mask & self.p.u(at + 8, 'Q'))

    def objects(self, page_at):
        """Which entries of a package are loaded object definitions."""
        p, table = self.p, self.p.u(page_at + 0x18, 'Q')
        if not table or not self.p.u(page_at + 0x10, 'Q') or p.u(table + 0x28, 'I') != NONE:
            return []
        kinds, stride, count = p.u(table + 8, 'Q'), p.u(table + 0x10, 'I'), p.u(p.u(table, 'Q') + 0x1C, 'H')
        if not kinds or not 4 <= stride <= 64 or count > 0x2000:
            return []
        b = p.read(kinds, stride * count)
        return [i for i in range(count) if struct.unpack_from('<I', b, i * stride)[0] == OBJECT]

    def loaded(self, tag):
        page = self.page(tag)
        return (tag & 0x1FFF) in self.objects(page)

    def sort(self, tag):
        """What sort of vehicle a loaded definition is, or None: no vehicle, or not one that can be called."""
        at = self.find(tag)
        head = self.p.some(at, 0x200) if at else b''
        mark = head.find(MARK)
        if len(head) < 0x200 or mark < 6 or head[mark - 6] != VEHICLE or self.needed() not in self.parts(at):
            return None
        return struct.unpack_from('<I', head, KIND_NAME)[0]

    def needed(self):
        return self.p.u(self.p.u(self.base + PART, 'Q'), 'I')

    def parts(self, at):
        """The classes of the parts a definition is made of."""
        p, out = self.p, set()
        parts = at + 8 + p.u(at + 8, 'Q')
        count, first = p.u(parts + 8, 'Q'), parts + 0x10 + p.u(parts + 0x10, 'Q') + 0x10
        for tag, in struct.iter_unpack('<I8x', p.read(first, 12 * min(count, 0x100))):
            part = self.find(tag)
            to = p.u(part + 0x18, 'Q') if part else 0
            if to:
                out.add(p.u(part + to + 0x14, 'I'))
        return out

    def vehicles(self, sparrow):
        """{sort: [definitions]} of what is loaded, can be called, and is made like that sparrow."""
        like = self.parts(self.find(sparrow))
        out, pages = {}, self.p.u(self.p.u(self.base + POOLS, 'Q'), 'Q')
        rows = self.p.read(pages + 0x400 * 64, PAGES * 64)
        for n in range(PAGES):
            if not (struct.unpack_from('<Q', rows, n * 64 + 0x10)[0] and struct.unpack_from('<Q', rows, n * 64 + 0x18)[0]):
                continue
            for tag in self.quietly(self.objects, pages + (0x400 + n) * 64) or ():
                sort = self.quietly(self.sort, FIRST + (n << 13) + tag)
                if sort is not None and len(like & self.parts(self.find(FIRST + (n << 13) + tag))) >= ALIKE * len(like):
                    out.setdefault(sort, []).append(FIRST + (n << 13) + tag)
        return out

    @staticmethod
    def quietly(look, at):
        """None for what is just being loaded or thrown out."""
        try:
            return look(at)
        except (OSError, struct.error, OverflowError):
            return None

    def own(self):
        """The Guardian's own record, or 0 while he is in no world."""
        pool = self.p.u(self.base + PLAYERS, 'Q')
        player = self.p.u(pool + 8, 'Q') if pool else 0
        handle = self.p.u(player + OWN, 'I') if player else NONE
        at = self.find(handle)
        return at if at and self.p.u(at + 0x24, 'I') == handle else 0


class Vehicles:
    """The choice on the page, kept in the game while `may()` says so."""

    def __init__(self, may, attach, file, away):
        """`file`: where it notes what it put in and what was there, for a page that was closed with a pick in.
        `away()`: the game plays, or may play, on a server. Asked anew before every write into it."""
        self.may, self.attach, self.file, self.away, self.lock = may, attach, file, away, threading.RLock()
        self.game, self.wanted, self.here, self.sparrow, self.sparrow_sort, self.put, self.note = None, None, {}, None, None, None, ''
        self.looked, self.allowed, self.asked = -99.0, False, -99.0

    def state(self):
        with self.lock:
            self.asked = time.monotonic()
            return {'chosen': self.wanted, 'note': self.note, 'in': self.put is not None,
                    'here': [{'id': k, 'name': NAMES.get(k, f'Vehicle {k & 0xFFFF:04X}')} for k in sorted(self.here) if k != self.sparrow_sort]}

    def choose(self, sort):
        with self.lock:
            if sort is not None and self.away():
                raise making.Wrong(SERVER)
            if sort is not None and sort not in self.here:
                raise making.Wrong('that vehicle is not loaded where you are')
            self.wanted = sort
            self.round()
            return {'ok': True, 'message': 'Your own sparrow comes again.' if sort is None else 'Call your sparrow: this comes instead. If one is out, call it again.'}

    def round(self):
        """Once: see where he is and what is loaded, and put the choice in or take it out."""
        with self.lock:
            now = time.monotonic()
            try:
                if self.game is None:
                    if not self.may():
                        return self.lost('Start the game with "This PC" servers.')
                    self.game = Game(*self.attach())
                    self.looked = -99.0
                own = self.game.own()
                if not own:
                    self.here, self.put = {}, None
                    self.note = 'Go into a world first.'
                    return
                if not self.wears(own):
                    self.here, self.put, self.note = {}, None, 'You wear no sparrow.'
                    return
                if now - self.looked > 5:
                    self.allowed, self.here, self.looked = self.may(), self.game.vehicles(self.sparrow) if self.sparrow_sort else {}, now
                self.keep(own)
            except ImportError:
                self.lost(NO_WAY)
            except (OSError, struct.error, OverflowError) as e:
                self.lost(str(e))

    def wears(self, own):
        """Learn which sparrow is his."""
        game, calls = self.game, self.game.p.u(own + CALLS, 'I')
        if calls in (0, NONE):
            return False
        if self.put is None and self.sparrow is None:
            left = self.left()
            if left and left[1] == calls and game.loaded(left[0]):
                self.sparrow, self.sparrow_sort, self.put = left[0], game.sort(left[0]), calls
        if calls != self.put:                       # what the game itself put there: the sparrow he wears
            if calls != self.sparrow:
                self.sparrow, self.sparrow_sort = calls, game.sort(calls) if game.loaded(calls) else None
            self.put = None
        return True

    def left(self):
        """(his sparrow, what was put in) of an earlier page in this same run of the game, or None."""
        try:
            with open(self.file, encoding='utf-8') as f:
                pid, sparrow, put = json.load(f)
            return (sparrow, put) if pid == self.game.p.pid else None
        except (OSError, ValueError, TypeError):
            return None

    def keep(self, own):
        game, calls = self.game, self.game.p.u(own + CALLS, 'I')
        self.note = '' if set(self.here) - {self.sparrow_sort} else 'No other vehicle is loaded where you are.'
        want = next((t for t in self.here.get(self.wanted, ()) if game.loaded(t) and game.sort(t) == self.wanted), None) if self.wanted and self.allowed else None
        if want is None:
            self.back(own)
        elif want != calls:
            if calls == self.put and game.loaded(calls):
                return                              # another one of the same sort is in and still there
            if self.write(own, want, note=True):
                self.put = want
            else:
                self.note = SERVER

    def write(self, own, tag, note=False):
        """The one place that changes the game. Never one that plays on a server."""
        if self.away():
            return False
        if note:
            with open(self.file, 'w', encoding='utf-8') as f:
                json.dump([self.game.p.pid, self.sparrow, tag], f)
        self.game.p.write(own + CALLS, struct.pack('<I', tag))
        return True

    def back(self, own):
        if self.put is not None and self.sparrow is not None and self.game.p.u(own + CALLS, 'I') == self.put:
            if not self.write(own, self.sparrow):
                return                              # still ours: it comes out once that is allowed again
        self.put = None

    def lost(self, why):
        self.game, self.here, self.put, self.sparrow, self.sparrow_sort, self.note = None, {}, None, None, None, why

    def end(self):
        """The page goes: his own sparrow again."""
        with self.lock:
            self.wanted = None
            try:
                own = self.game.own() if self.game else 0
                if own:
                    self.back(own)
            except (OSError, struct.error, OverflowError):
                pass

    def run(self):
        """Quick while a choice is in, slow while the page only looks, not at all while nobody does."""
        while True:
            if self.wanted is not None or time.monotonic() - self.asked < 30:
                self.round()
            time.sleep(0.2 if self.wanted is not None else 2)
