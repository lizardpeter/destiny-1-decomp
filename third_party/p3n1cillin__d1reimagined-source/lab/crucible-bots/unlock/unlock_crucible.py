# SPDX-License-Identifier: GPL-2.0-or-later
"""Unlock the Crucible page of the Director for this session (crucible-bots mod).

The Director shows a playlist only when its unlock flags are set. The game keeps the flags it
evaluates in a derived "plane" in memory: byte 0 = valid, then 0x2000 flags, 2 = set
(d1reimagined's tools/ps4_setup/d1-unlocks.py documents it; evaluator 0x28CFB0 tests [plane+4+i]==2).
d1reimagined's lab filled the Crucible page in October 2026 by setting every flag except a few;
this does the same:

  * finds the plane by scanning the game's memory for the flags the Orbit session already serves
    (98 = the Crucible page, 419 and 440) with only 0/1/2 bytes between them,
  * saves the original plane to backups/ (nothing here is written to your save),
  * sets the twelve flags the Director reads (measured on this PC, see main) on top of the game's own;
    with --all, every flag EXCEPT 306, 3872, 3876, 3877 (they break the game) and 3874 ("this account
    is permanently banned from the Crucible"), the lab's October method, which also locks activities,
  * keeps watching while the game runs and sets them again if the game rebuilds the plane.

It changes only the running game's memory; closing the game undoes it. Expect the event popups
(Eververse, Festival of the Lost, ...) to show again once: they are unlock flags too.
"""
import ast
import json
import os
import re
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
MOD = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(MOD, 'bodylab'))
import guest  # noqa: E402
N = 0x2000
KEEP_CLEAR = {306, 3872, 3874, 3876, 3877}
NEEDLE = re.compile(rb'\x02[\x00-\x02]{320}\x02[\x00-\x02]{20}\x02', re.S)   # flags 98, 419, 440


def log(m):
    print(time.strftime('%H:%M:%S'), m, flush=True)


def running_emulator():
    """The folder of the running client's program, or None."""
    c = guest.find()
    return os.path.dirname(c.exe) if c else None


def open_client():
    """(memory, base) of the running game (guest.py), or an exit that says why not, as d1-winguest.py's own."""
    try:
        p, base = guest.attach()
    except guest.GuestError as exc:
        sys.exit(str(exc))
    print(f'the game: process {p.pid}, its program at {base:#x}')
    return p, base


def load_winguest():
    """What d1-winguest.py of the release knows about the client (its constants and functions), with guest.py's way into the game in the place of its own. Its
    lines that load Windows' libraries are left out: they are the only ones that need Windows."""
    cfg = json.load(open(os.path.join(MOD, 'mod.json'), encoding='utf-8'))
    app = os.path.normpath(os.path.join(MOD, cfg.get('d1reimagined_app', '../../d1reimagined/app')))
    setup = os.path.join(app, 'tools', 'ps4_setup')
    sys.path.insert(0, setup)
    path = os.path.join(setup, 'd1-winguest.py')
    with open(path, encoding='utf-8') as f:
        tree = ast.parse(f.read(), path)
    windows = {'k32', 'ntdll'}
    tree.body = [n for n in tree.body if not (isinstance(n, (ast.Assign, ast.Expr)) and any(isinstance(q, ast.Name) and q.id in windows for q in ast.walk(n)))]
    g = {'__name__': 'd1_winguest_lib', '__file__': path}
    exec(compile(tree, path, 'exec'), g)
    g.update(Proc=guest.Proc, open_client=open_client, patch_code=lambda p, addr, data: p.patch(addr, data))
    return g


def find_planes(p):
    found, chunk = set(), 1 << 24
    for b0, sz, _ in list(p.regions(0x100000000, 0x1000000000, writable=True)):
        for c in range(0, sz, chunk):
            buf = p.some(b0 + c, min(chunk + 400, sz - c))
            for m in NEEDLE.finditer(buf):
                flags = b0 + c + m.start() - 98
                if flags in found:
                    continue
                try:
                    plane = p.read(flags - 4, 4 + N)
                except OSError:
                    continue
                body = plane[4:]
                if plane[0] == 1 and max(body) <= 2 and body[98] == 2 and body[419] == 2 and body[440] == 2:
                    found.add(flags)
    return sorted(found)


def main():
    watch = '--once' not in sys.argv
    log('waiting for the game (load into orbit first)...')
    g = None
    while True:
        emu = running_emulator()
        if emu:
            os.environ['D1_SHADPS4'] = emu
            try:
                g = g or load_winguest()
                p, base = g['open_client']()
                break
            except SystemExit as e:
                log(f'not attached yet: {e}')
            except Exception as e:
                log(f'not attached yet: {type(e).__name__}: {e}')
        time.sleep(5)
    # The flags the Director reads while drawing the destinations and the Crucible page, measured on
    # this PC on 9 Dec 2026 (diagnose.py: 0x28CFE0 reads on the plane). Setting EVERY flag (the lab's
    # October method) also locked activities: some unlock expressions test that a flag is NOT set.
    # So only these are added on top of what the game has; --all restores the old behaviour.
    director = {98, 159, 170, 185, 1634, 2539, 2549, 3558, 3587, 3850, 4146, 6515}
    all_mode = '--all' in sys.argv
    want = bytes(0 if i in KEEP_CLEAR else 2 for i in range(N)) if all_mode else None
    os.makedirs(os.path.join(HERE, 'backups'), exist_ok=True)
    planes, last_scan = [], 0
    while True:
        if not running_emulator():
            log('game closed: done')
            return
        if not planes and time.time() - last_scan > 10:
            last_scan = time.time()
            log('scanning the game memory for the unlock flags (takes a little while)...')
            planes = find_planes(p)
            if not planes:
                log('not found yet: are you in orbit with your Guardian? retrying in 10 s')
            else:
                log(f'found {len(planes)} flag plane(s): ' + ', '.join(hex(x) for x in planes))
        for flags in list(planes):
            try:
                cur = p.read(flags, N)
                head = p.read(flags - 4, 1)[0]
            except OSError:
                planes.remove(flags); continue
            if head != 1 or max(cur) > 2:
                log(f'plane {flags:#x} moved or was freed; will rescan')
                planes.remove(flags); continue
            # the bytes we must not touch stay as the game has them
            if all_mode:
                new = bytearray(want)
                for i in KEEP_CLEAR:
                    new[i] = cur[i]
            else:
                new = bytearray(cur)
                for i in director:
                    new[i] = 2
            if cur != bytes(new):
                if not all(cur[i] == 2 for i in director):   # the game's own flags: keep a copy
                    bk = os.path.join(HERE, 'backups', f'plane-{flags:x}-{time.strftime("%Y%m%d-%H%M%S")}.bin')
                    open(bk, 'wb').write(cur)
                p.write(flags, bytes(new))
                log(f'unlocked: {sum(1 for b in new if b == 2)} flags set at {flags:#x} (Crucible playlists, Private Match)')
        if not watch and planes:
            return
        time.sleep(3)


if __name__ == '__main__':
    try:
        main()
    except KeyboardInterrupt:
        pass
