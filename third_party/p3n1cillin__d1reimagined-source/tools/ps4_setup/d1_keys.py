# SPDX-License-Identifier: GPL-2.0-or-later
"""Send pad keys to the shadPS4 window from Python: what tools/d1-pad.ps1 does, without a PowerShell
start per press.

    press('Hold:W:700', 'NumPad2', gap=150)

Key names are System.Windows.Forms.Keys names as d1-pad.ps1 takes them (W/A/S/D left stick, I/J/K/L
camera, NumPad2 cross, NumPad6 circle, NumPad4 square, NumPad8 triangle, Return options, Up/Down/
Left/Right d-pad, Q/U L1/R1, E/O L2/R2). LShiftKey and LControlKey are the left Shift and Ctrl,
MouseLeft and MouseRight the mouse buttons (replay: sprint, crouch, fire, aim). "Hold:<key>:<ms>" holds a key (default 120 ms). The window is
brought to the front first when it isn't, as d1-pad.ps1 does; the emulator ignores keys sent to an
unfocused window. Each press stamps d1-pad-last.txt beside this file for the idle guard.

d1-walk.py pressed every key through `powershell -File d1-pad.ps1`: a PowerShell start of 0.3-0.6 s
for each turn and each forward pulse, about doubling the time of a walk.
"""
import ctypes
import ctypes.wintypes as wt
import os
import ntpath
import re
import time

_SPECIAL = {'Return': 0x0D, 'Escape': 0x1B, 'Space': 0x20, 'Up': 0x26, 'Down': 0x28, 'Left': 0x25,
            'Right': 0x27, 'Tab': 0x09, 'Back': 0x08}
_HOLD = re.compile(r'^Hold:(\w+(?:\+\w+)*):(\d+)$')


# Left Shift and Left Ctrl (sprint and crouch in the PC layout) and the two mouse buttons (fire and aim).
# The mouse buttons use their real virtual-key codes (VK_LBUTTON 1, VK_RBUTTON 2) and are sent as
# WM_*BUTTON messages at the window centre (posted) or mouse_event (not posted).
_MODIFIER = {'LShiftKey': 0xA0, 'LControlKey': 0xA2}
_MOUSE = {'MouseLeft': 0x01, 'MouseRight': 0x02}
# A posted WM_KEYDOWN carries the generic VK (the side is in the scan code, as Windows delivers it).
_POST_VK = {0xA0: 0x10, 0xA2: 0x11}
# (down message, up message, down wParam) per mouse VK; mouse_event flags (down, up)
_MOUSE_MSG = {0x01: (0x201, 0x202, 0x0001), 0x02: (0x204, 0x205, 0x0002)}
_MOUSE_EVENT = {0x01: (0x0002, 0x0004), 0x02: (0x0008, 0x0010)}


def vk(name):
    """The virtual-key code of a System.Windows.Forms.Keys name used by the pad."""
    if name in _MODIFIER:
        return _MODIFIER[name]
    if name in _MOUSE:
        return _MOUSE[name]
    if name in _SPECIAL:
        return _SPECIAL[name]
    if re.fullmatch(r'NumPad[0-9]', name):
        return 0x60 + int(name[-1])
    if re.fullmatch(r'D[0-9]', name):
        return 0x30 + int(name[-1])
    if re.fullmatch(r'F([1-9]|1[0-2])', name):
        return 0x6F + int(name[1:])
    if re.fullmatch(r'[A-Z]', name):
        return ord(name)
    raise ValueError(f'unknown pad key {name!r}')


def parse(keys):
    """[(names, vks, hold_ms)] for keys given as d1-pad.ps1 takes them (comma-joined is fine too).
    A chord is keys joined by '+' ('W+NumPad2', 'Hold:W+NumPad2:900'); names and vks are tuples."""
    out = []
    for item in keys:
        for k in (x for x in str(item).split(',') if x):
            m = _HOLD.match(k)
            spec, hold = (m.group(1), int(m.group(2))) if m else (k, 120)
            names = tuple(spec.split('+'))
            out.append((names, tuple(vk(n) for n in names), hold))
    return out


def key_flags(code):
    """The arrow cluster is E0-prefixed; without it SDL sees the matching numpad key.

    Windows maps both Down and NumPad2 to scan 0x50, even with MAPVK_VK_TO_VSC_EX on
    some layouts. Preserve the distinction explicitly for the arrow keys this driver supports.
    See Microsoft's Keyboard Input Overview, Extended-Key Flag.
    """
    return 1 if 0x25 <= code <= 0x28 else 0  # KEYEVENTF_EXTENDEDKEY


def _is_emulator(title, exe):
    """True for the emulator's game window: owned by shadPS4.exe (a release build titles it "Destiny"),
    or, when the owner can't be read, titled shadPS4 as a development build does."""
    if exe:
        return ntpath.basename(exe).lower() == 'shadps4.exe'  # a Windows path, on any host
    return title.startswith('shadPS4')


def _owner_exe(h):
    """The image path of the process that owns window h, or '' when it can't be read."""
    user32, k32 = ctypes.windll.user32, ctypes.windll.kernel32
    k32.OpenProcess.restype = wt.HANDLE
    pid = wt.DWORD()
    user32.GetWindowThreadProcessId(h, ctypes.byref(pid))
    proc = k32.OpenProcess(0x1000, False, pid.value)  # PROCESS_QUERY_LIMITED_INFORMATION
    if not proc:
        return ''
    try:
        buf, size = ctypes.create_unicode_buffer(1024), wt.DWORD(1024)
        return buf.value if k32.QueryFullProcessImageNameW(proc, 0, buf, ctypes.byref(size)) else ''
    finally:
        k32.CloseHandle(proc)


def _window():
    user32 = ctypes.windll.user32
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def each(h, _):
        if not user32.IsWindowVisible(h):
            return True
        title = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(h, title, 256)
        if title.value and _is_emulator(title.value, _owner_exe(h)):
            found.append(h)
        return True

    user32.EnumWindows(each, 0)
    return found[0] if found else None


def _focus(h):
    user32 = ctypes.windll.user32
    if user32.GetForegroundWindow() == h:
        return True
    user32.keybd_event(0x12, 0, 0, 0)          # an Alt tap lets SetForegroundWindow through
    user32.keybd_event(0x12, 0, 2, 0)
    user32.ShowWindow(h, 9)
    user32.SetForegroundWindow(h)
    time.sleep(0.25)
    return user32.GetForegroundWindow() == h


def post_lparam(code, scan, down):
    """The WM_KEYDOWN/WM_KEYUP lParam d1-pad.ps1 -Post builds: repeat 1, scan code, the extended
    flag (bit 24) for the arrow cluster, and the previous-state and transition bits on key-up."""
    lparam = 1 | (scan << 16) | (0x01000000 if key_flags(code) else 0)
    return lparam if down else lparam | 0xC0000000


def _centre(user32, h):
    """The client-area centre of window h as a mouse-message lParam (MAKELONG(x, y))."""
    r = wt.RECT()
    user32.GetClientRect(h, ctypes.byref(r))
    return ((r.bottom // 2) << 16) | ((r.right // 2) & 0xFFFF)


def post_mode(post=None):
    """Explicit post wins; None reads D1_KEYS_POST ("1" = posted)."""
    return os.environ.get('D1_KEYS_POST') == '1' if post is None else bool(post)


def _event(user32, h, posted, code, scan, is_down):
    """One key or mouse-button transition, posted to window h or sent as real input."""
    if code in _MOUSE_MSG:
        if posted:
            down_msg, up_msg, wparam = _MOUSE_MSG[code]
            user32.PostMessageW(h, down_msg if is_down else up_msg, wparam if is_down else 0, _centre(user32, h))
        else:
            user32.mouse_event(_MOUSE_EVENT[code][0 if is_down else 1], 0, 0, 0, 0)
    elif posted:
        user32.PostMessageW(h, 0x100 if is_down else 0x101, _POST_VK.get(code, code), post_lparam(code, scan, is_down))
    else:
        user32.keybd_event(code, scan, key_flags(code) | (0 if is_down else 2), 0)


class Held:
    """Keys or buttons held down until release() (a walk-state such as sprint, held while another
    process presses the movement keys). Same names and posting rules as press(). A key whose release
    failed stays listed, so a later release() tries it again."""

    def __init__(self, *keys, post=None):
        self.posted = post_mode(post)
        self.user32 = ctypes.windll.user32
        self.h = _window()
        if not self.h:
            raise RuntimeError('No shadPS4 window')
        self.down = []
        for _names, codes, _hold in parse(keys):
            for code in codes:
                scan = 0 if code in _MOUSE_MSG else self.user32.MapVirtualKeyW(code, 0)
                try:
                    _event(self.user32, self.h, self.posted, code, scan, True)
                except Exception:
                    self.release()
                    raise
                self.down.append((code, scan))

    def release(self):
        """Release in reverse order; safe to call again."""
        errors = []
        for code, scan in reversed(list(self.down)):
            try:
                _event(self.user32, self.h, self.posted, code, scan, False)
            except Exception as e:      # keep going: never leave a later key down
                errors.append(e)
            else:
                self.down.remove((code, scan))
        if errors:
            raise errors[0]


def press(*keys, gap=150, post=None):
    """Press the keys in order; raises RuntimeError when there is no shadPS4 window.

    Posted mode (post=True, or D1_KEYS_POST=1) sends WM_KEYDOWN/WM_KEYUP with PostMessage: no focus,
    no Alt tap, no keybd_event, so it works with the desktop locked (the emulator reads the
    messages from its own queue)."""
    posted = post_mode(post)
    plan = parse(keys)
    user32 = ctypes.windll.user32
    h = _window()
    if not h:
        raise RuntimeError('No shadPS4 window')
    stamp = None
    # Beside this file, where d1-pad.ps1 stamps it and d1-idle-guard.sh reads it (the guard presses
    # keys after 300 s without a stamp).
    tools = os.path.dirname(os.path.abspath(__file__))
    for names, codes, hold in plan:
        if not posted and not _focus(h):
            continue
        scans = [0 if code in _MOUSE_MSG else user32.MapVirtualKeyW(code, 0) for code in codes]

        pressed = []
        try:
            for code, scan in zip(codes, scans):
                _event(user32, h, posted, code, scan, True)
                pressed.append((code, scan))
            time.sleep(hold / 1000)
        finally:
            # Release in reverse whatever went down, even if a later key of the chord failed.
            for code, scan in reversed(pressed):
                _event(user32, h, posted, code, scan, False)
        stamp = int(time.time())
        time.sleep(gap / 1000)
    if stamp and tools:
        try:
            with open(os.path.join(tools, 'd1-pad-last.txt'), 'w') as f:
                f.write(str(stamp))
        except OSError:
            pass
