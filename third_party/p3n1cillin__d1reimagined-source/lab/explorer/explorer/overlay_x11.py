# SPDX-License-Identifier: GPL-2.0-or-later
"""overlay.py for Linux: the line of text and the list of places over the game, and the keyboard while the game is in front.

It is X11, on a Wayland desktop too: the explorer starts the game as an X11 window (XWayland, part of every such desktop). There,
windows of our own can lie on top of it without taking a click or the focus, the state of the keyboard can be asked for while the
game has it, and the list's keys can be taken before the game sees them. The text is drawn with cairo, which every desktop has.
Without any of this the explorer works the same, only without the line, the list and the keys: type in the terminal instead.
"""
import ctypes, os, time
from ctypes import byref, c_char_p, c_double, c_int, c_long, c_uint, c_ulong, c_void_p

from overlay import AGAIN, FOOT, ROW, TOP, WIDE

BACK, TEXT, DIM, PICK = (0.078, 0.110, 0.141, 0.92), (0.910, 0.941, 0.957, 1), (0.565, 0.635, 0.690, 1), (0.118, 0.290, 0.439, 1)
# the keys by the numbers explore.py knows them under (Windows' virtual keys), and the names of the list's keys: their X11 key symbols
WATCHED = {0x24: 0xFF50, 0x21: 0xFF55, 0x22: 0xFF56, 0x23: 0xFF57, 0x2D: 0xFF63, 0x2E: 0xFFFF}
LIST_KEYS = {'up': 0xFF52, 'down': 0xFF54, 'left': 0xFF51, 'right': 0xFF53, 'pageup': 0xFF55, 'pagedown': 0xFF56, 'enter': 0xFF0D, 'enter#': 0xFF8D,
             'back': 0xFF08, 'close': 0xFF1B, **{str(d): 0x30 + d for d in range(10)}, **{f'{d}#': 0xFFB0 + d for d in range(10)}}
KEY_PRESS, KEY_RELEASE, EXPOSE, MAPPING = 2, 3, 12, 34


class VisualInfo(ctypes.Structure):
    _fields_ = [('visual', c_void_p), ('id', c_ulong), ('screen', c_int), ('depth', c_int), ('cls', c_int), ('red', c_ulong), ('green', c_ulong), ('blue', c_ulong),
                ('colours', c_int), ('bits', c_int)]


class Attributes(ctypes.Structure):
    _fields_ = [('back_pixmap', c_ulong), ('back_pixel', c_ulong), ('border_pixmap', c_ulong), ('border_pixel', c_ulong), ('bit_gravity', c_int),
                ('win_gravity', c_int), ('backing', c_int), ('planes', c_ulong), ('pixel', c_ulong), ('save_under', c_int), ('events', c_long),
                ('not_passed', c_long), ('override', c_int), ('colormap', c_ulong), ('cursor', c_ulong)]


class Event(ctypes.Union):
    class Key(ctypes.Structure):
        _fields_ = [('type', c_int), ('serial', c_ulong), ('sent', c_int), ('display', c_void_p), ('window', c_ulong), ('root', c_ulong), ('sub', c_ulong),
                    ('time', c_ulong), ('x', c_int), ('y', c_int), ('x_root', c_int), ('y_root', c_int), ('state', c_uint), ('keycode', c_uint), ('same', c_int)]
    _fields_ = [('type', c_int), ('key', Key), ('room', c_long * 24)]


class Extents(ctypes.Structure):
    _fields_ = [(n, c_double) for n in ('x', 'y', 'width', 'height', 'x_advance', 'y_advance')]


def _x11():
    x = ctypes.CDLL('libX11.so.6')
    P, W = c_void_p, c_ulong
    for name, back, args in (
            ('XOpenDisplay', P, [c_char_p]), ('XCloseDisplay', c_int, [P]), ('XDefaultScreen', c_int, [P]), ('XDefaultRootWindow', W, [P]),
            ('XDefaultVisual', P, [P, c_int]), ('XDefaultDepth', c_int, [P, c_int]), ('XMatchVisualInfo', c_int, [P, c_int, c_int, c_int, P]),
            ('XCreateColormap', W, [P, W, P, c_int]),
            ('XCreateWindow', W, [P, W, c_int, c_int, c_uint, c_uint, c_uint, c_int, c_uint, P, c_ulong, P]), ('XDestroyWindow', c_int, [P, W]),
            ('XStoreName', c_int, [P, W, c_char_p]), ('XMapRaised', c_int, [P, W]), ('XUnmapWindow', c_int, [P, W]),
            ('XMoveResizeWindow', c_int, [P, W, c_int, c_int, c_uint, c_uint]), ('XFlush', c_int, [P]), ('XSync', c_int, [P, c_int]), ('XPending', c_int, [P]),
            ('XNextEvent', c_int, [P, P]), ('XRefreshKeyboardMapping', c_int, [P]), ('XQueryKeymap', c_int, [P, P]),
            ('XKeysymToKeycode', ctypes.c_ubyte, [P, W]), ('XGrabKey', c_int, [P, c_int, c_uint, W, c_int, c_int, c_int]), ('XUngrabKey', c_int, [P, c_int, c_uint, W]),
            ('XkbSetDetectableAutoRepeat', c_int, [P, c_int, P]), ('XGetInputFocus', c_int, [P, P, P]), ('XInternAtom', W, [P, c_char_p, c_int]),
            ('XGetWindowProperty', c_int, [P, W, W, c_long, c_long, c_int, W, P, P, P, P, P]), ('XFree', c_int, [P]), ('XQueryTree', c_int, [P, W, P, P, P, P]),
            ('XGetGeometry', c_int, [P, W, P, P, P, P, P, P, P]), ('XTranslateCoordinates', c_int, [P, W, W, c_int, c_int, P, P, P]),
            ('XSetErrorHandler', P, [P])):
        f = getattr(x, name)
        f.restype, f.argtypes = back, args
    return x


def _cairo():
    c = ctypes.CDLL('libcairo.so.2')
    P, D = c_void_p, c_double
    for name, back, args in (
            ('cairo_xlib_surface_create', P, [P, c_ulong, P, c_int, c_int]), ('cairo_surface_destroy', None, [P]), ('cairo_surface_flush', None, [P]), ('cairo_create', P, [P]),
            ('cairo_destroy', None, [P]), ('cairo_scale', None, [P, D, D]), ('cairo_push_group', None, [P]), ('cairo_pop_group_to_source', None, [P]),
            ('cairo_set_operator', None, [P, c_int]), ('cairo_set_source_rgba', None, [P, D, D, D, D]), ('cairo_paint', None, [P]), ('cairo_rectangle', None, [P, D, D, D, D]),
            ('cairo_fill', None, [P]), ('cairo_select_font_face', None, [P, c_char_p, c_int, c_int]), ('cairo_set_font_size', None, [P, D]),
            ('cairo_text_extents', None, [P, c_char_p, P]), ('cairo_move_to', None, [P, D, D]), ('cairo_show_text', None, [P, c_char_p])):
        f = getattr(c, name)
        f.restype, f.argtypes = back, args
    return c


class Overlay:
    def __init__(self):
        self.d = self.line = self.sheet = self.pid = None
        self.text, self.until, self.shown = '', 0.0, None
        self.list, self.drawn, self.up = None, None, None                    # the list: what it shows, what is drawn, where it is on the screen
        self.taken, self.hits, self.held = False, [], set()                  # its keys: taken from the game, pressed, still held
        self.codes, self.map, self.pids, self.was = {}, bytes(32), {}, None
        self.why = ''
        if not os.environ.get('DISPLAY'):
            self.why = 'there is no X11 display'
            return
        try:
            self._make()
        except (OSError, AttributeError) as e:
            self.d = None
            self.why = f'{e}'

    def _make(self):
        self.x, self.c = x, _ = _x11(), _cairo()
        self._ignore = ctypes.CFUNCTYPE(c_int, c_void_p, c_void_p)(lambda d, e: 0)      # a window may be gone when we ask for it: Xlib would end us
        x.XSetErrorHandler(ctypes.cast(self._ignore, c_void_p))
        d = x.XOpenDisplay(None)
        if not d:
            raise OSError('the X11 display does not answer')
        try:                                                                  # nor when the desktop goes away
            self._gone = ctypes.CFUNCTYPE(None, c_void_p, c_void_p)(self._lost)
            x.XSetIOErrorExitHandler.argtypes = [c_void_p, c_void_p, c_void_p]
            x.XSetIOErrorExitHandler(d, ctypes.cast(self._gone, c_void_p), None)
        except AttributeError:
            pass
        screen, self.root = x.XDefaultScreen(d), x.XDefaultRootWindow(d)
        self.pid_atom = x.XInternAtom(d, b'_NET_WM_PID', 0)
        x.XkbSetDetectableAutoRepeat(d, 1, None)
        v = VisualInfo()
        if x.XMatchVisualInfo(d, screen, 32, 4, byref(v)):                    # a little of the game shines through, where the desktop can do that
            self.visual, depth = v.visual, 32
        else:
            self.visual, depth = x.XDefaultVisual(d, screen), x.XDefaultDepth(d, screen)
        a = Attributes(back_pixel=0, border_pixel=0, override=1, colormap=x.XCreateColormap(d, self.root, self.visual, 0), events=1 << 15)
        made = []
        for name in (b'Destiny explorer', b'Destiny explorer places'):
            w = x.XCreateWindow(d, self.root, 0, 0, 10, 10, 0, depth, 1, self.visual, 1 << 1 | 1 << 3 | 1 << 9 | 1 << 11 | 1 << 13, byref(a))
            x.XStoreName(d, w, name)
            made.append(w)
        self._no_clicks(d, made)
        self.d, (self.line, self.sheet) = d, made
        x.XSync(d, 0)

    @staticmethod
    def _no_clicks(d, windows):
        """No part of them takes the mouse: clicks go to the game below."""
        e = ctypes.CDLL('libXext.so.6')
        e.XShapeCombineRectangles.argtypes = [c_void_p, c_ulong, c_int, c_int, c_int, c_void_p, c_int, c_int, c_int]
        for w in windows:
            e.XShapeCombineRectangles(d, w, 2, 0, 0, None, 0, 0, 0)

    def _lost(self, *_):
        self.d = None

    # -- the game's window and the keyboard --------------------------------------------------------------------------------
    def _owner(self, w):
        """The program a window belongs to (its own word, _NET_WM_PID; asked of the windows around it too)."""
        x, d, first = self.x, self.d, w
        if w in self.pids:
            return self.pids[w]
        kind, form, n, more, data, pid = c_ulong(), c_int(), c_ulong(), c_ulong(), c_void_p(), 0
        for _ in range(8):
            if w <= 1 or w == self.root:
                break
            if x.XGetWindowProperty(d, w, self.pid_atom, 0, 1, 0, 6, byref(kind), byref(form), byref(n), byref(more), byref(data)) == 0 and data.value:
                pid = ctypes.cast(data, ctypes.POINTER(c_ulong))[0] if n.value else 0
                x.XFree(data)
                if pid:
                    break
            root, parent, kids, count = c_ulong(), c_ulong(), c_void_p(), c_uint()
            if not x.XQueryTree(d, w, byref(root), byref(parent), byref(kids), byref(count)):
                break
            if kids.value:
                x.XFree(kids)
            w = parent.value
        if len(self.pids) > 200:
            self.pids.clear()
        if pid:                                              # one that does not say so yet may say so in a moment
            self.pids[first] = pid
        return pid

    def _front(self):
        """The window with the keyboard when it is the game's."""
        if not self.d or not self.pid:
            return None
        w, back = c_ulong(), c_int()
        self.x.XGetInputFocus(self.d, byref(w), byref(back))
        return w.value if w.value > 1 and self._owner(w.value) == self.pid else None

    def _place(self, w):
        """Where a window is on the screen: x, y, width, height."""
        root, sub, x, y, wide, high, border, depth = c_ulong(), c_ulong(), c_int(), c_int(), c_uint(), c_uint(), c_uint(), c_uint()
        if not self.x.XGetGeometry(self.d, w, byref(root), byref(x), byref(y), byref(wide), byref(high), byref(border), byref(depth)):
            return None
        self.x.XTranslateCoordinates(self.d, w, self.root, 0, 0, byref(x), byref(y), byref(sub))
        return x.value, y.value, wide.value, high.value

    def _learn(self):
        """Which key of this keyboard is which."""
        names = {**{code: s for code, s in WATCHED.items()}, **LIST_KEYS}
        self.codes = {n: self.x.XKeysymToKeycode(self.d, s) for n, s in names.items()}

    def in_front(self, pid):
        self.pid = pid
        front = self._front()
        if front and front != self.was:
            self._learn()
        self.was = front
        if front:
            m = (ctypes.c_ubyte * 32)()
            self.x.XQueryKeymap(self.d, m)
            self.map = bytes(m)
        else:
            self.map = bytes(32)
        return front is not None

    def pressed(self, code):
        k = self.codes.get(code, 0)
        return bool(k) and bool(self.map[k >> 3] >> (k & 7) & 1)

    # -- the list -------------------------------------------------------------------------------------------------------------
    def sheet_is(self, content):
        """What the list shows ({title, number, typed, rows, pick, foot}), or None to close it."""
        self.list = content

    def keys(self):
        """The list's keys pressed since the last call, by name."""
        hits, self.hits = self.hits, []
        return hits

    def _take(self, on):
        """Take the list's keys away from the game, or give them back."""
        if on == self.taken:
            return
        self.taken = on
        for name in LIST_KEYS:
            k = self.codes.get(name, 0)
            if k and on:
                self.x.XGrabKey(self.d, k, 1 << 15, self.root, 0, 1, 1)
            elif k:
                self.x.XUngrabKey(self.d, k, 1 << 15, self.root)
        self.held = {n for n in LIST_KEYS if self.pressed(n)} if on else set()      # what is down already was meant for something else

    def _press(self, name):
        if name not in self.held or name in AGAIN:
            self.hits.append(name.rstrip('#'))
        self.held.add(name)

    # -- drawing ----------------------------------------------------------------------------------------------------------------
    def _draw(self, w, wide, high, scale, paint):
        """One window, drawn aside and put there at once."""
        c, s = self.c, self.c.cairo_xlib_surface_create(self.d, w, self.visual, wide, high)
        cr = c.cairo_create(s)
        c.cairo_push_group(cr)
        c.cairo_set_operator(cr, 1)
        c.cairo_set_source_rgba(cr, *BACK)
        c.cairo_paint(cr)
        c.cairo_set_operator(cr, 2)
        c.cairo_scale(cr, scale, scale)
        paint(cr)
        c.cairo_pop_group_to_source(cr)
        c.cairo_set_operator(cr, 1)
        c.cairo_paint(cr)
        c.cairo_destroy(cr)
        c.cairo_surface_flush(s)
        c.cairo_surface_destroy(s)

    def _font(self, cr, big):
        self.c.cairo_select_font_face(cr, b'sans-serif', 0, 1 if big else 0)
        self.c.cairo_set_font_size(cr, 21.0 if big else 17.0)

    def _wide(self, cr, text):
        e = Extents()
        self.c.cairo_text_extents(cr, text.encode(), byref(e))
        return e.x_advance

    def _put(self, cr, text, x0, x1, y, colour, big=False, right=False):
        """Text on the base line y between x0 and x1, cut short when it is too long."""
        self._font(cr, big)
        if self._wide(cr, text) > x1 - x0:
            while text and self._wide(cr, text + '...') > x1 - x0:
                text = text[:-1]
            text += '...'
        self.c.cairo_set_source_rgba(cr, *colour)
        self.c.cairo_move_to(cr, x1 - self._wide(cr, text) if right else x0, y)
        self.c.cairo_show_text(cr, text.encode())

    def _sheet(self, cr, high):
        q = self.list
        self._put(cr, q['title'], 24, WIDE - 230, 40, TEXT, big=True)
        self._put(cr, q['number'], WIDE - 230, WIDE - 24, 40, TEXT if q['typed'] else DIM, big=q['typed'], right=True)
        for i, (number, name, how) in enumerate(q['rows']):
            y = TOP + ROW * i
            if i == q['pick']:
                self.c.cairo_set_source_rgba(cr, *PICK)
                self.c.cairo_rectangle(cr, 12, y, WIDE - 24, ROW)
                self.c.cairo_fill(cr)
            self._put(cr, str(number), 16, 78, y + 22, DIM, right=True)
            self._put(cr, name, 94, WIDE - 130, y + 22, TEXT)
            self._put(cr, how, WIDE - 130, WIDE - 24, y + 22, DIM, right=True)
        for i, line in enumerate(q['foot']):
            self._put(cr, line, 24, WIDE - 24, high - FOOT + 28 + 28 * i, DIM if i else TEXT)

    # -- again and again ----------------------------------------------------------------------------------------------------------
    def show(self, text, seconds=5):
        self.text, self.until = text, time.monotonic() + seconds
        self.shown = None                                    # placed again by the next pump

    def pump(self, front=None):
        """Keys, and what is on the screen; called again and again."""
        if not self.d:
            return
        e = Event()
        while self.d and self.x.XPending(self.d):
            self.x.XNextEvent(self.d, byref(e))
            if e.type in (KEY_PRESS, KEY_RELEASE):
                for name in LIST_KEYS:
                    if self.codes.get(name) == e.key.keycode:
                        if e.type == KEY_RELEASE:
                            self.held.discard(name)
                        elif self.list:
                            self._press(name)
                        break
            elif e.type == EXPOSE:
                if e.key.window == self.sheet:
                    self.drawn = None
                elif e.key.window == self.line and self.shown:
                    self._draw_line()
            elif e.type == MAPPING:
                self.x.XRefreshKeyboardMapping(byref(e))
        if not self.d:
            return
        front = front or self._front()
        at = self._place(front) if front and (self.list or self.text) else None
        self._pump_list(at)
        want = bool(self.text) and time.monotonic() < self.until and at is not None and not self.up
        if want and not self.shown:
            self._place_line(at)
        elif not want and self.shown:
            self.x.XUnmapWindow(self.d, self.line)
            self.shown = None
        if self.text and time.monotonic() >= self.until:
            self.text = ''
        self.x.XFlush(self.d)

    @staticmethod
    def _scale(high):
        """The size of the letters goes with the game's window: made for 1080 lines."""
        return max(0.75, min(3.0, high / 1080))

    def _place_line(self, at):
        k, size = self._scale(at[3]), []

        def measure(cr):
            self._font(cr, True)
            size.append(self._wide(cr, self.text))
        self._draw(self.line, 10, 10, 1.0, measure)
        k = min(k, at[2] / (size[0] + 56)) if at[2] > 200 else k
        wide, high = int((size[0] + 56) * k), int(46 * k)
        self.x.XMoveResizeWindow(self.d, self.line, at[0] + (at[2] - wide) // 2, at[1] + at[3] // 9, wide, high)
        self.x.XMapRaised(self.d, self.line)
        self.shown = (wide, high, k)
        self._draw_line()

    def _draw_line(self):
        wide, high, k = self.shown
        self._draw(self.line, wide, high, k, lambda cr: self._put(cr, self.text, 28, wide / k, 30, TEXT, big=True))

    def _pump_list(self, at):
        want = bool(self.list) and at is not None
        self._take(want)
        if want:
            k, high = self._scale(at[3]), TOP + ROW * self.list['lines'] + FOOT
            k = min(k, at[2] / WIDE, at[3] / high) if at[2] > 200 and at[3] > 200 else k
            place = (at[0] + int(at[2] - WIDE * k) // 2, at[1] + max(0, int(at[3] - high * k) // 2), int(WIDE * k), int(high * k))
            if self.up != place:
                self.x.XMoveResizeWindow(self.d, self.sheet, *place)
                self.x.XMapRaised(self.d, self.sheet)
                self.up, self.drawn = place, None
            if self.drawn != self.list:
                self._draw(self.sheet, place[2], place[3], k, lambda cr: self._sheet(cr, high))
                self.drawn = self.list
        elif self.up:
            self.x.XUnmapWindow(self.d, self.sheet)
            self.up = None

    def close(self):
        if self.d:
            self._take(False)
            for w in (self.line, self.sheet):
                self.x.XDestroyWindow(self.d, w)
            self.x.XCloseDisplay(self.d)
            self.d = None
