# SPDX-License-Identifier: GPL-2.0-or-later
"""Item maker: a page on this PC that puts your own guns, armour, sparrows and shaders together (README.md).

Run item-maker.bat (Linux: ./item-maker.sh), then http://127.0.0.1:8779. It works with the project's item manager as a
library: the Guardian is read, an item given and the server told in the ways the item manager does all three.
"""
import atexit
import json
import os
import signal
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)  # the release's own Python does not do it
import catalogue  # noqa: E402
import making  # noqa: E402
import vehicles  # noqa: E402

PORT = int(os.environ.get('D1_ITEM_MAKER_PORT', '8779'))
PAGE = {'/': ('index.html', 'text/html; charset=utf-8'), '/maker.js': ('maker.js', 'text/javascript; charset=utf-8'),
        '/maker.css': ('maker.css', 'text/css; charset=utf-8')}
BODY_MAX = 200_000


class Maker:
    def __init__(self, im):
        self.im, self.gear, self.perks, self.most, self.stats = im, {}, {}, {}, {}
        self.note, self.ready = 'Starting', False
        self.vehicles = vehicles.Vehicles(lambda: im.responder_running() and making.is_on(im._store_dir()), lambda: vehicles.way_in(im.REPO).attach(),
                                          os.path.join(im.DATA, 'item-maker-vehicle.json'),
                                          lambda: im.process_running('d1-relay') is not False)  # every hosted session has one

    def say(self, text):
        self.note = text
        print(text, flush=True)

    def start(self):
        """Read everything the page needs; the first time the perks come out of the game, which takes a few minutes."""
        im = self.im
        try:
            os.makedirs(im.W(im.WORK), exist_ok=True)
            im.ensure_names()
            im.ITEMS.update(im.load_items())
            self.gear = catalogue.gear(im, im.ITEMS)
            if not self.gear:
                return self.say('The names of the items are missing. Connect to the internet and start again.')
            self.most, self.stats = catalogue.limits(self.gear.values()), catalogue.stat_names(im)
            self.perks = {p['id']: p for p in catalogue.perks(im, im.ITEMS, self.say)}
            self.ready = True
            self.say(f'{len(self.gear)} items, {len(self.perks)} perks')
        except Exception as e:  # said on the page instead of lost in a window
            self.say(f'Could not start: {e}')

    def server_knows(self):
        """Whether the installed server reads made items at all: one built before this does not hold the knob's name."""
        name = 'd1-responder' + ('.exe' if os.name == 'nt' else '')
        exe = os.path.join(os.path.dirname(self.im._oracle_path()), name)
        try:
            with open(exe, 'rb') as f:
                return b'D1_CUSTOM_ITEMS' in f.read()
        except OSError:
            return None

    def cls(self):
        rec = self.im.read_store()
        return making.class_number(self.im.guardian_class(self.im.current_profile(rec)))

    def state(self):
        im = self.im
        out = {'ready': self.ready, 'note': self.note, 'running': im.responder_running(), 'server': self.server_knows(), 'held': [],
               'on': making.is_on(im._store_dir())}
        if not self.ready:
            return out
        made = making.load(im._store_dir())
        g = im.guardian()
        out.update(editable=g['editable'], cls=self.cls())
        for h in g['held']:
            item = self.gear.get(h['content'])
            if h['instance'] and item:
                out['held'].append({'instance': h['instance'], 'content': h['content'], 'equipped': h['equipped'], 'made': made.get(h['instance'], {}).get('maker')})
        return out

    def refit(self, instance):
        """Make a change count at once when the game is on; otherwise it does when the Guardian next puts the item on."""
        if not making.is_on(self.im._store_dir()):
            return 'Saved. It counts once you switch your items on.'
        if not self.im.responder_running():
            return 'Saved. It counts when you next play.'
        self.im.control(f'refit {instance}')
        return 'Saved. If you wear it, look at it now; otherwise put it on.'

    def switch(self, on):
        """Made items count in the game, or not. What is worn changes at once: every item of the file is fitted again."""
        if type(on) is not bool:
            raise ValueError('on is true or false')
        store = self.im._store_dir()
        making.switch(store, on)
        items = making.load(store)
        if items and self.im.responder_running():
            self.im.control('\n'.join(f'refit {instance}' for instance in items))  # one write: the server takes it line by line
        return {'ok': True, 'on': on, 'message': 'Your items are on.' if on else 'Your items are off: the game shows the originals.'}

    def compiled(self, pick):
        return making.compile_item(self.gear, self.perks, self.most, pick, self.cls())

    def save(self, instance, pick):
        held = {h['instance']: h['content'] for h in self.state()['held']}
        if instance not in held:
            raise making.Wrong('you no longer have that item')
        making.put(self.im._store_dir(), instance, self.compiled(dict(pick, base=held[instance])))
        return {'ok': True, 'instance': instance, 'message': self.refit(instance)}

    def make(self, pick):
        """A new item for the Guardian, and what is different about it."""
        item, before = self.compiled(pick), {h['instance'] for h in self.state()['held']}
        given = self.im.give(pick['base'], 1, self.im.MAX_LIGHT_LEVEL)
        new = [h['instance'] for h in self.state()['held'] if h['instance'] not in before and h['content'] == pick['base']]
        if not new:  # the server records an item once the game has taken it
            with open(os.path.join(self.im.DATA, 'state.json'), encoding='utf-8') as f:
                new = [json.load(f)['last_soid']]
        making.put(self.im._store_dir(), new[0], item)
        return {'ok': True, 'instance': new[0], 'message': 'Made. Put it on in the game.' if given.get('delivered') else given['message']}

    def reset(self, instance):
        making.put(self.im._store_dir(), instance, None)
        said = self.refit(instance) if making.is_on(self.im._store_dir()) else ''
        return {'ok': True, 'message': said.replace('Saved', 'Back to the original') or 'Back to the original.'}

    def shared(self, instance):
        item = making.load(self.im._store_dir()).get(instance)
        if not item:
            raise making.Wrong('save the item first')
        return making.share(self.gear, self.perks, item)


def handler(maker):
    im = maker.im

    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def _send(self, code, body, kind='application/json'):
            data = body if isinstance(body, bytes) else json.dumps(body).encode()
            self.send_response(code)
            for k, v in (('Content-Type', kind), ('Content-Length', str(len(data))), ('Cache-Control', 'no-store'),
                         ('Content-Security-Policy', "default-src 'self'; img-src 'self' data:; frame-ancestors 'none'")):
                self.send_header(k, v)
            self.end_headers()
            self.wfile.write(data)

        def _mine(self):
            """Only this PC's own page: no other site's, whatever name it gives this address."""
            port = self.server.server_address[1]
            hosts = (f'127.0.0.1:{port}', f'localhost:{port}')
            origin = self.headers.get('Origin')
            return self.headers.get('Host') in hosts and (origin is None or origin in [f'http://{h}' for h in hosts])

        def _answer(self, fn):
            try:
                with im.LOCK:
                    out = fn()
                self._send(200, out)
            except (making.Wrong, im.Refused) as e:
                self._send(200, {'ok': False, 'error': str(e)})
            except (KeyError, TypeError, ValueError) as e:
                self._send(400, {'ok': False, 'error': f'{type(e).__name__}: {e}'})
            except Exception as e:
                self._send(500, {'ok': False, 'error': f'{type(e).__name__}: {e}'})

        def do_GET(self):
            if not self._mine():
                return self._send(403, {'error': 'local only'})
            where, _, query = self.path.partition('?')
            if where in PAGE:
                name, kind = PAGE[where]
                with open(os.path.join(HERE, 'web', name), 'rb') as f:
                    return self._send(200, f.read(), kind)
            if where.startswith('/icon/'):
                name = os.path.basename(where)
                file = os.path.join(im.ICONS, name)
                if not os.path.isfile(file) and not im.lazy_icon(name):
                    return self._send(404, {'error': 'no picture'})
                with open(file, 'rb') as f:
                    return self._send(200, f.read(), 'image/png' if name.endswith('.png') else 'image/jpeg')
            if where == '/api/state':
                return self._answer(maker.state)
            if where == '/api/parts':
                return self._answer(lambda: {'gear': list(maker.gear.values()), 'perks': list(maker.perks.values()),
                                             'stats': maker.stats, 'most': maker.most})
            if where == '/api/vehicles':                                                    # not under the lock: it waits for nothing of the Guardian's
                return self._send(200, maker.vehicles.state())
            if where == '/api/share':
                return self._answer(lambda: maker.shared(query.partition('=')[2]))
            self._send(404, {'error': 'not found'})

        def do_POST(self):
            size = int(self.headers.get('Content-Length') or 0)
            if not self._mine() or self.headers.get('Content-Type') != 'application/json' or size > BODY_MAX:
                self.close_connection = True
                return self._send(403, {'error': 'refused'})
            body = self.rfile.read(size)
            routes = {'/api/save': lambda b: maker.save(b['instance'], b['pick']), '/api/make': lambda b: maker.make(b['pick']),
                      '/api/reset': lambda b: maker.reset(b['instance']), '/api/switch': lambda b: maker.switch(b['on']),
                      '/api/vehicle': lambda b: maker.vehicles.choose(b['id']),
                      '/api/unshare': lambda b: {'ok': True, 'pick': making.unshare(maker.gear, b['text'])}}
            if self.path not in routes:
                return self._send(404, {'error': 'not found'})
            self._answer(lambda: routes[self.path](json.loads(body)))
    return Handler


def end_with(pid, lock, before=lambda: None):
    """Started by the item manager (--parent PID): end when it does, however it ended; never in the middle of a change."""
    if os.name == 'nt':  # not by reading a pipe: a read that waits on stdin can hold up the helpers this program starts
        import ctypes
        kernel = ctypes.windll.kernel32
        kernel.OpenProcess.restype = ctypes.c_void_p
        parent = kernel.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
        if parent:
            kernel.WaitForSingleObject(ctypes.c_void_p(parent), 0xFFFFFFFF)
    else:
        while os.getppid() == pid:
            time.sleep(1)
    with lock:
        before()
        os._exit(0)


ON_CLOSE = []  # Windows calls into it: it has to stay


def end_on_close(end):
    """A closed window or a stop from outside must not leave the vehicle in the game: `end` runs then too. Ctrl+C and a normal
    end are left to atexit."""
    if os.name == 'nt':
        import ctypes
        from ctypes import wintypes

        def closing(event):
            if event:  # 0 is Ctrl+C, which Python takes itself
                end()
            return False  # and Windows goes on ending the program
        ON_CLOSE.append(ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.DWORD)(closing))
        ctypes.windll.kernel32.SetConsoleCtrlHandler(ON_CLOSE[-1], True)
    else:
        for number in (signal.SIGTERM, signal.SIGHUP):
            signal.signal(number, lambda *_: sys.exit(0))  # atexit runs `end`


def main():
    im = catalogue.item_manager()
    maker = Maker(im)
    if '--parent' in sys.argv:
        threading.Thread(target=end_with, args=(int(sys.argv[sys.argv.index('--parent') + 1]), im.LOCK, maker.vehicles.end), daemon=True).start()
    if '--check' in sys.argv:  # everything but the page, in this window
        maker.start()
        print(f'server reads made items: {maker.server_knows()}')
        return 0 if maker.ready else 1
    server = ThreadingHTTPServer(('127.0.0.1', PORT), handler(maker))
    threading.Thread(target=maker.start, daemon=True).start()
    threading.Thread(target=maker.vehicles.run, daemon=True).start()
    atexit.register(maker.vehicles.end)
    end_on_close(maker.vehicles.end)
    print(f'Item maker: http://127.0.0.1:{PORT}  (close this window to stop)', flush=True)
    if '--no-browser' not in sys.argv:
        import webbrowser
        webbrowser.open(f'http://127.0.0.1:{PORT}')
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == '__main__':
    sys.exit(main())
