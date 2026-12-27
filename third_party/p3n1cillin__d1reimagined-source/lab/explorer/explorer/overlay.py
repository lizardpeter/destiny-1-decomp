# SPDX-License-Identifier: GPL-2.0-or-later
"""What the explorer shows over the game (fullscreen window or windowed): one line of text for a few seconds, and the list of
places; and the keyboard while the game is in front.

Two plain windows of our own that lie on top, take no clicks and no focus, and only show while the game's window is in front.
While the list is open its keys (arrows, digits, Enter ...) are taken as hot keys, so they do not reach the game.
If anything about it fails, the explorer works the same, only without the line and the list. (On Linux: overlay_x11.py.)
"""
import ctypes, os, time

WS_POPUP, EX = 0x80000000, 0x00000008 | 0x00000020 | 0x00000080 | 0x00080000 | 0x08000000   # topmost, click-through, no taskbar button, layered, no focus
BACK, TEXT, DIM, PICK = 0x00241C14, 0x00F4F0E8, 0x00B0A290, 0x00704A1E      # 0x00BBGGRR
WIDE, ROW, TOP, FOOT = 760, 31, 62, 74   # the list: its width, a line, the room above and below the lines
LIST_KEYS = {'up': 0x26, 'down': 0x28, 'left': 0x25, 'right': 0x27, 'pageup': 0x21, 'pagedown': 0x22, 'enter': 0x0D, 'back': 0x08, 'close': 0x1B,
             **{str(d): 0x30 + d for d in range(10)}, **{f'{d}#': 0x60 + d for d in range(10)}}     # digits twice: the row, the number block
AGAIN = ('up', 'down', 'pageup', 'pagedown', 'back')       # these repeat while they are held


class Overlay:
    why = ''                             # why it does not work here (overlay_x11.py, linux.py)

    def __init__(self):
        self.hwnd = self.sheet = self.pid = None
        self.text, self.until, self.shown = '', 0.0, False
        self.list, self.drawn, self.up = None, None, False                     # the list: what it shows, what is drawn, is it on the screen
        self.taken, self.lost, self.hits, self.held = False, {}, [], set()     # its keys: taken from the game, not to be had, pressed, still held
        self.user = None
        if os.name != 'nt':
            return
        try:
            self._make()
        except Exception:                # only the line and the list are lost
            self.hwnd = self.sheet = None

    def _make(self):
        from ctypes import wintypes as wt
        self.wt = wt
        u, g, k = ctypes.WinDLL('user32', use_last_error=True), ctypes.WinDLL('gdi32', use_last_error=True), ctypes.WinDLL('kernel32', use_last_error=True)
        self.user, self.gdi = u, g
        lresult = ctypes.c_ssize_t
        proc = ctypes.WINFUNCTYPE(lresult, wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM)

        class WndClass(ctypes.Structure):
            _fields_ = [('style', wt.UINT), ('proc', proc), ('cls', ctypes.c_int), ('wnd', ctypes.c_int), ('inst', wt.HANDLE), ('icon', wt.HANDLE),
                        ('cursor', wt.HANDLE), ('back', wt.HANDLE), ('menu', wt.LPCWSTR), ('name', wt.LPCWSTR)]

        class Paint(ctypes.Structure):
            _fields_ = [('dc', wt.HANDLE), ('erase', wt.BOOL), ('rect', wt.RECT), ('restore', wt.BOOL), ('update', wt.BOOL), ('room', ctypes.c_byte * 32)]
        self.Paint = Paint
        k.GetModuleHandleW.restype, k.GetModuleHandleW.argtypes = wt.HANDLE, [wt.LPCWSTR]
        u.DefWindowProcW.restype, u.DefWindowProcW.argtypes = lresult, [wt.HWND, wt.UINT, wt.WPARAM, wt.LPARAM]
        u.CreateWindowExW.restype = wt.HWND
        u.CreateWindowExW.argtypes = [wt.DWORD, wt.LPCWSTR, wt.LPCWSTR, wt.DWORD, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.HWND, wt.HANDLE, wt.HANDLE, wt.LPVOID]
        u.SetLayeredWindowAttributes.argtypes = [wt.HWND, wt.DWORD, ctypes.c_ubyte, wt.DWORD]
        u.SetWindowPos.argtypes = [wt.HWND, wt.HWND, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wt.UINT]
        u.ShowWindow.argtypes = [wt.HWND, ctypes.c_int]
        u.DestroyWindow.argtypes = [wt.HWND]
        u.InvalidateRect.argtypes = [wt.HWND, ctypes.c_void_p, wt.BOOL]
        u.BeginPaint.restype, u.BeginPaint.argtypes = wt.HANDLE, [wt.HWND, ctypes.POINTER(Paint)]
        u.EndPaint.argtypes = [wt.HWND, ctypes.POINTER(Paint)]
        u.GetClientRect.argtypes = u.GetWindowRect.argtypes = [wt.HWND, ctypes.POINTER(wt.RECT)]
        u.FillRect.argtypes = [wt.HANDLE, ctypes.POINTER(wt.RECT), wt.HANDLE]
        u.DrawTextW.argtypes = [wt.HANDLE, wt.LPCWSTR, ctypes.c_int, ctypes.POINTER(wt.RECT), wt.UINT]
        u.PeekMessageW.argtypes = [ctypes.POINTER(wt.MSG), wt.HWND, wt.UINT, wt.UINT, wt.UINT]
        u.DispatchMessageW.restype, u.DispatchMessageW.argtypes = lresult, [ctypes.POINTER(wt.MSG)]
        u.GetDC.restype, u.GetDC.argtypes = wt.HANDLE, [wt.HWND]
        u.ReleaseDC.argtypes = [wt.HWND, wt.HANDLE]
        u.GetForegroundWindow.restype = wt.HWND
        u.GetWindowThreadProcessId.argtypes = [wt.HWND, ctypes.POINTER(wt.DWORD)]
        u.GetAsyncKeyState.restype, u.GetAsyncKeyState.argtypes = ctypes.c_short, [ctypes.c_int]
        u.RegisterHotKey.argtypes = [wt.HWND, ctypes.c_int, wt.UINT, wt.UINT]
        u.UnregisterHotKey.argtypes = [wt.HWND, ctypes.c_int]
        g.CreateCompatibleDC.restype, g.CreateCompatibleDC.argtypes = wt.HANDLE, [wt.HANDLE]
        g.CreateCompatibleBitmap.restype, g.CreateCompatibleBitmap.argtypes = wt.HANDLE, [wt.HANDLE, ctypes.c_int, ctypes.c_int]
        g.BitBlt.argtypes = [wt.HANDLE] + [ctypes.c_int] * 4 + [wt.HANDLE, ctypes.c_int, ctypes.c_int, wt.DWORD]
        g.DeleteObject.argtypes = g.DeleteDC.argtypes = [wt.HANDLE]
        g.CreateSolidBrush.restype, g.CreateSolidBrush.argtypes = wt.HANDLE, [wt.DWORD]
        g.CreateFontW.restype = wt.HANDLE
        g.CreateFontW.argtypes = [ctypes.c_int] * 5 + [wt.DWORD] * 8 + [wt.LPCWSTR]
        g.SelectObject.restype, g.SelectObject.argtypes = wt.HANDLE, [wt.HANDLE, wt.HANDLE]
        g.SetTextColor.argtypes = [wt.HANDLE, wt.DWORD]
        g.SetBkMode.argtypes = [wt.HANDLE, ctypes.c_int]
        g.GetTextExtentPoint32W.argtypes = [wt.HANDLE, wt.LPCWSTR, ctypes.c_int, ctypes.POINTER(wt.SIZE)]
        self.brush, self.pick_brush = g.CreateSolidBrush(BACK), g.CreateSolidBrush(PICK)
        self.font = g.CreateFontW(-24, 0, 0, 0, 600, 0, 0, 0, 1, 0, 0, 5, 0, 'Segoe UI')
        self.small = g.CreateFontW(-19, 0, 0, 0, 400, 0, 0, 0, 1, 0, 0, 5, 0, 'Segoe UI')
        self._proc = proc(self._message)          # kept, or Python would drop it while Windows still calls it
        inst = k.GetModuleHandleW(None)
        c = WndClass(0, self._proc, 0, 0, inst, None, None, None, None, 'D1ExplorerLine')
        u.RegisterClassW(ctypes.byref(c))
        self.hwnd = u.CreateWindowExW(EX, 'D1ExplorerLine', 'Destiny explorer', WS_POPUP, 0, 0, 10, 10, None, None, inst, None)
        self.sheet = u.CreateWindowExW(EX, 'D1ExplorerLine', 'Destiny explorer places', WS_POPUP, 0, 0, 10, 10, None, None, inst, None)
        for h, solid in ((self.hwnd, 225), (self.sheet, 238)):
            if h:
                u.SetLayeredWindowAttributes(h, 0, solid, 2)

    def _message(self, hwnd, msg, w, l):
        if msg == 0x000F and hwnd == self.sheet and self.list:
            p, r = self.Paint(), self.wt.RECT()
            dc = self.user.BeginPaint(hwnd, ctypes.byref(p))
            self.user.GetClientRect(hwnd, ctypes.byref(r))
            mem, page = self.gdi.CreateCompatibleDC(dc), self.gdi.CreateCompatibleBitmap(dc, r.right, r.bottom)      # drawn aside first: no flicker
            old = self.gdi.SelectObject(mem, page)
            self._sheet(mem, r)
            self.gdi.BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, 0x00CC0020)
            self.gdi.SelectObject(mem, old)
            self.gdi.DeleteObject(page)
            self.gdi.DeleteDC(mem)
            self.user.EndPaint(hwnd, ctypes.byref(p))
            return 0
        if msg == 0x000F and self.text:           # WM_PAINT
            p, r = self.Paint(), self.wt.RECT()
            dc = self.user.BeginPaint(hwnd, ctypes.byref(p))
            self.user.GetClientRect(hwnd, ctypes.byref(r))
            self.user.FillRect(dc, ctypes.byref(r), self.brush)
            old = self.gdi.SelectObject(dc, self.font)
            self.gdi.SetTextColor(dc, TEXT)
            self.gdi.SetBkMode(dc, 1)
            self.user.DrawTextW(dc, self.text, -1, ctypes.byref(r), 0x0001 | 0x0004 | 0x0020 | 0x0800)
            self.gdi.SelectObject(dc, old)
            self.user.EndPaint(hwnd, ctypes.byref(p))
            return 0
        return self.user.DefWindowProcW(hwnd, msg, w, l)

    def _sheet(self, dc, r):
        """The list: title, lines (number, name, how you arrive), what the keys do."""
        q, box = self.list, self.wt.RECT
        self.user.FillRect(dc, ctypes.byref(r), self.brush)
        self.gdi.SetBkMode(dc, 1)

        def put(text, x0, y0, x1, y1, colour, font, how):
            self.gdi.SelectObject(dc, font)
            self.gdi.SetTextColor(dc, colour)
            self.user.DrawTextW(dc, text, -1, ctypes.byref(box(x0, y0, x1, y1)), how | 0x0004 | 0x0020 | 0x0800 | 0x8000)
        put(q['title'], 24, 12, r.right - 230, TOP - 8, TEXT, self.font, 0)
        put(q['number'], r.right - 230, 12, r.right - 24, TOP - 8, TEXT if q['typed'] else DIM, self.font if q['typed'] else self.small, 2)
        for i, (number, name, how) in enumerate(q['rows']):
            y = TOP + ROW * i
            if i == q['pick']:
                self.user.FillRect(dc, ctypes.byref(box(12, y, r.right - 12, y + ROW)), self.pick_brush)
            put(str(number), 16, y, 78, y + ROW, DIM, self.small, 2)
            put(name, 94, y, r.right - 130, y + ROW, TEXT, self.small, 0)
            put(how, r.right - 130, y, r.right - 24, y + ROW, DIM, self.small, 2)
        for i, line in enumerate(q['foot']):
            put(line, 24, r.bottom - FOOT + 8 + 28 * i, r.right - 24, r.bottom - FOOT + 36 + 28 * i, DIM if i else TEXT, self.small, 0)

    # -- the list ---------------------------------------------------------------------------------------------------------
    def sheet_is(self, content):
        """What the list shows ({title, number, typed, rows, pick, foot}), or None to close it."""
        self.list = content

    def keys(self):
        """The list's keys pressed since the last call, by name."""
        hits, self.hits = self.hits, []
        return hits

    def _take(self, on):
        """Take the list's keys away from the game (hot keys), or give them back. A key another program has is only watched."""
        if on == self.taken:
            return
        self.taken = on
        for i, (name, code) in enumerate(LIST_KEYS.items(), 1):
            if on:
                if not self.user.RegisterHotKey(None, i, 0 if name in AGAIN else 0x4000, code):
                    self.lost[name] = code
            elif name not in self.lost:
                self.user.UnregisterHotKey(None, i)
        if not on:
            self.lost, self.held = {}, set()

    # -- the line ---------------------------------------------------------------------------------------------------------
    def show(self, text, seconds=5):
        self.text, self.until = text, time.monotonic() + seconds
        self.shown = False                          # placed again by the next pump

    def pump(self, front=None):
        """Draw, move or hide the line; called again and again. `front`: the game's window, for a test."""
        if not self.hwnd:
            return
        m = self.wt.MSG()
        for _ in range(50):
            if not self.user.PeekMessageW(ctypes.byref(m), None, 0, 0, 1):
                break
            if m.message == 0x0312:                  # WM_HOTKEY
                names = list(LIST_KEYS)
                if self.list and 0 < m.wParam <= len(names):
                    self.hits.append(names[m.wParam - 1].rstrip('#'))
                continue
            self.user.DispatchMessageW(ctypes.byref(m))
        front = front or self._front()
        self._pump_list(front)
        want = bool(self.text) and time.monotonic() < self.until and front is not None and not self.up
        if want and not self.shown:
            size, r = self.wt.SIZE(), self.wt.RECT()
            dc = self.user.GetDC(self.hwnd)
            old = self.gdi.SelectObject(dc, self.font)
            self.gdi.GetTextExtentPoint32W(dc, self.text, len(self.text), ctypes.byref(size))
            self.gdi.SelectObject(dc, old)
            self.user.ReleaseDC(self.hwnd, dc)
            self.user.GetWindowRect(front, ctypes.byref(r))
            wide, high = size.cx + 56, size.cy + 22
            x, y = r.left + (r.right - r.left - wide) // 2, r.top + (r.bottom - r.top) // 9
            self.user.SetWindowPos(self.hwnd, ctypes.c_void_p(-1), x, y, wide, high, 0x0010 | 0x0040)     # topmost, no focus, show
            self.user.InvalidateRect(self.hwnd, None, True)
            self.shown = True
        elif not want and self.shown:
            self.user.ShowWindow(self.hwnd, 0)
            self.shown = False
        if self.text and time.monotonic() >= self.until:
            self.text = ''

    def _pump_list(self, front):
        want = bool(self.list) and front is not None and bool(self.sheet)
        self._take(want)
        for name, code in self.lost.items():
            if self.pressed(code):
                if code not in self.held:
                    self.held.add(code)
                    self.hits.append(name.rstrip('#'))
            else:
                self.held.discard(code)
        if want and (not self.up or self.drawn != self.list):
            r = self.wt.RECT()
            self.user.GetWindowRect(front, ctypes.byref(r))
            high = TOP + ROW * self.list['lines'] + FOOT
            self.user.SetWindowPos(self.sheet, ctypes.c_void_p(-1), r.left + (r.right - r.left - WIDE) // 2, r.top + max(0, (r.bottom - r.top - high) // 2), WIDE, high,
                                   0x0010 | 0x0040)
            self.user.InvalidateRect(self.sheet, None, False)
            self.drawn, self.up = self.list, True
        elif not want and self.up:
            self.user.ShowWindow(self.sheet, 0)
            self.up = False

    def _front(self):
        """The window in front when it is the game's."""
        if not self.user or not self.pid:
            return None
        h, pid = self.user.GetForegroundWindow(), self.wt.DWORD()
        if h:
            self.user.GetWindowThreadProcessId(h, ctypes.byref(pid))
        return h if h and pid.value == self.pid else None

    def in_front(self, pid):
        self.pid = pid
        return self._front() is not None

    def pressed(self, code):
        return bool(self.user) and bool(self.user.GetAsyncKeyState(code) & 0x8000)

    def close(self):
        if self.user:
            try:
                self._take(False)
                for h in (self.hwnd, self.sheet):
                    if h:
                        self.user.DestroyWindow(h)
            except Exception:
                pass
            self.hwnd = self.sheet = None
