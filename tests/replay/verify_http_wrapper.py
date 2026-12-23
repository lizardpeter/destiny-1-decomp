"""external_libraries/demonware/http_wrapper.cpp (DemonWare's web requests) and engine/platform/web_worker.cpp (the engine's
queue of them, made) against the original (native replay, replay.py): the same console calls, messages, results and objects
over random states and failures. The enhanced overrides (P0109, P0110) use the PC's request (pc_http.h) instead and never the
console's; what they do with each answer is checked step by step, also when another thread aborts or starts anew meanwhile.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("0122ce20", "http_init"), ("0122d140", "http_shutdown"), ("0122d410", "http_abort"), ("0122d560", "http_parse_uri"),
    ("0122d6e0", "http_set_connection_and_request"), ("0122d8d0", "http_set_request_headers"), ("0122dcf0", "http_start_upload"),
    ("0122df50", "http_start_post"), ("0122e140", "http_perform_operation"), ("0009ea30", "web_worker_create"))]
CASES = {"http_perform_operation": 40000}
PATCHED = [0x01229780, 0x01229790, 0x0123f1b0, 0x01228070, 0x01224590, 0x012245c0, 0x01230de0, 0x01231000, 0x012ac1a0,
           0x012ac190, 0x012aafb0, 0x012ac1b0, 0x012ac1c0, 0x012ac1d0, 0x012ac1e0, 0x012ac1f0, 0x012ac200, 0x012ac210,
           0x012ac220, 0x012ac230, 0x012ac240, 0x012ac250, 0x012ac260, 0x012ac280, 0x012ac270, 0x012ac290,
           0x012ac2a0, 0x0122f1c0, 0x012a3a30, 0x012a3a50, 0x012a3a70, 0x0122c610, 0x0122c680, 0x0122cd50,
           0x0122f4a0, 0x01232800, 0x0009d640, 0x000652b0, 0x012aafa0, 0x000f6530, 0x000f5720, 0x000f2bb0,
           0x000f6550, 0x0009ec20, 0x000c22b0]
# Under test themselves, and called by these: stand-ins only then.
OWN = {0x0122d140: 45, 0x0122d560: 46, 0x0122d6e0: 47, 0x0122d8d0: 48, 0x0122ce20: 49}
CALLS = {"http_init": [0x0122d140], "http_start_upload": [0x0122d560, 0x0122d6e0, 0x0122d8d0],
         "http_start_post": [0x0122d560, 0x0122d6e0, 0x0122d8d0], "web_worker_create": [0x0122ce20]}
CONSOLE = ("console", "library", "template", "judge", "patience", "tries", "abort", "pieces", "size", "uri", "connection", "request",
           "header", "no header", "send", "code", "length", "read", "explain", "watch", "seconds", "trust", "certificate", "say", "init",
           "alloc", "free", "GONE", "connect ", "parse", "headers", "shutdown")
LENT = {"strlen": 0x012aa810, "memcpy": 0x012aa7c0}


def expected(lines, op, size, taking, giving, room, cancelled):
    """What the PC's request must be asked, in order, given what it answered: (done, moved, code, the lines after)."""
    at = 0
    def step(text):
        nonlocal at
        assert at < len(lines) and lines[at].startswith(text), (text, lines[at:at + 2], lines)
        at += 1
        return lines[at - 1][len(text):].split()
    def peek(text): return at < len(lines) and lines[at].startswith(text)
    def others():
        nonlocal at, cancelled
        while at < len(lines) and lines[at].startswith(("ABORT", "AGAIN", "cancelled", "WEB address", "WEB new", "lock", "unlock")):
            cancelled |= lines[at] in ("ABORT", "cancelled")
            at += 1
    def send(what, n):
        step(f"WEB send {what} {n:x}")
        aborted = peek("ABORT") or peek("AGAIN")
        others()
        if not peek("failed"):
            assert not aborted, lines  # an abort, or a newer request, stops this one itself
            return True
        step("failed")
        return False
    def receive(low, high):
        got = step("WEB receive ")[0]
        return (False, 0) if got == "failed" else (low <= int(got) <= high, int(got))
    done, moved, code = False, 0, 0
    if op == 1:
        while True:
            if taking:
                step(f"take 1 piece+0 2000 {moved:x}")
                others()
                n, what = int(step("took ")[0]), "piece+0"
                if n < 0 or n > 0x2000: break
            else: n, what = min(size - moved, 0x2800), f"data+{moved:x}"
            if n and (cancelled or not send(what, n)): break
            if n: moved += n
            else:
                done, code = receive(200, 201)
                if done: done = int(step("WEB read_full object+fc 400 = ")[0]) >= 0
                break
    elif op == 2:
        done, code = receive(200, 299)
        if done and not giving:
            told = step("WEB size ")[0]
            if told != "unknown" and int(told) > size: done = (step("LOG "), False)[1]
        while done:
            if cancelled: done = False
            elif giving:
                n = int(step("WEB read_full piece+0 2000 = ")[0])
                if n > 0: step(f"give 1 piece+0 {n:x}")
            elif moved == size: n = -abs(int(step("WEB read elsewhere 1 = ")[0]))  # more than there is room for
            else: n = int(step(f"WEB read data+{moved:x} {size - moved:x} = ")[0])
            if not done or n <= 0:
                done = done and n == 0
                break
            moved += n
    elif op == 3: done, code = receive(204, 204)
    elif op == 4: done, code = receive(200, 299)
    elif op == 6 and send("data+0", size):
        moved = size
        if not cancelled:
            done, code = receive(200, 201)
            if done:
                n = int(step(f"WEB read_full answer+0 {room:x} = ")[0])
                done, moved = n >= 0, n if n >= 0 else moved
    return done, moved, code, lines[at:]


def check(name, log):
    lines = log.splitlines()
    i = next(i for i, x in enumerate(lines) if x.startswith("given"))
    j = next(j for j, x in enumerate(lines) if x.startswith("= "))
    op, state, size, taking, giving, room, cancelled, ready = map(int, lines[i].split()[1:])
    calls, gave = lines[i + 1:j], int(lines[j][2:])
    body = [x for x in lines if x.startswith("body ")]
    lines = [x for x in lines if not x.startswith("body ")]
    after = lines[j + 1].split()[1:]
    state_after, moved, code, fault, request, work, cancelled_after = map(int, after[:7])
    end = lines[-1].split()
    assert not [x for x in lines if x.startswith(CONSOLE)], log
    assert end == ["left", "0", "0"] or name == "web_worker_create", log  # nothing is leaked
    assert log.count("\nlock") == log.count("\nunlock"), log
    had = "WEB new 1" in lines[:i]
    web = [x[4:] for x in calls if x.startswith("WEB")]
    if name == "http_init": assert after[9] == "1" and ("end thread object+0 1 1" in calls) == bool(ready), log
    elif name == "http_shutdown":
        assert after[9] == "0" and calls[:2] == ["lock object+a8", "unlock object+a8"] and calls[2] == "end thread object+0 1 " + str(ready), log
        assert (calls[3:] == ["lock object+a8", "WEB end 1", "unlock object+a8"]) if had else not web, log
        assert (work, request) == (0, 0), log
    elif name == "http_abort": assert calls == ["lock object+a8", "unlock object+a8"] and cancelled_after == 1 and work == had, log
    elif name == "http_parse_uri":
        assert gave == web[0].startswith("address 'h") and state_after == (state if gave else 3), log
        assert web[1:] == ([f"new {had + 1}"] + ["end 1"] * had if gave else []) and work == (gave or had), log
    elif name == "http_set_connection_and_request": assert gave == 1 and request == 1 and not web, log
    elif name == "http_set_request_headers":
        assert gave == 1 and web[0].startswith("header X-TransactionID: ") and len([x for x in web if x.startswith("range")]) == 1, log
        assert ("header Destination: a place" in web) == ("header Overwrite: T" in web), log
    elif name in ("http_start_upload", "http_start_post"):
        taking_now = name == "http_start_upload" and after[10] == "1"
        starts = [x for x in calls if x.startswith("start")]
        good = web[0].startswith("address 'h")
        assert starts in ([], [f"start object+0 {6 if name[-1] == 't' else 1}"]) and gave == state_after == (1 if starts else 3), log
        assert bool(starts) == (good and after[8] != "4294967295"), log
        assert after[7] == "data+5" and (code, fault, cancelled_after) == (0, 0, 0), log
        if starts:
            assert body == ["body 0 1" if taking_now and after[8] == "0" else f"body {after[8]} 0"], log
            assert request == 1 and any(x.startswith("header X-TransactionID") for x in web), log
            assert ("header Content-Type: text/plain" in web) == (name == "http_start_post"), log
    elif name == "web_worker_create":
        assert calls[:3] == ["base object+0", "stream object+508", "stream object+510"] and "thread object+0 1" in calls, log
        wake, lock, running, slots, queue_lock, count = lines[j + 2].split()[1:]
        assert state_after == 0 and (running, slots, queue_lock, count) == ("1", "4", "0", "0"), log
        assert (wake == "-1" and lock == "0") or "commit" in calls, log
    else:
        middle = calls[2:]
        assert calls[:2] == ["lock object+a8", "unlock object+a8"], log
        done, want, status, rest = expected(middle, op, size, taking, giving, room, bool(cancelled))
        again = "AGAIN" in calls
        assert rest[0].startswith("LOG http: http://host/path -> ") and rest[1] == "lock object+a8" and rest[-1] == "unlock object+a8", (rest, log)
        assert ("WEB end 1" in rest) and work == request == again, log  # a newer request stays, the old one ends once nobody works on it
        assert state_after == (2 if done and state == 1 else state if state == 2 else 3), (done, log)
        assert (moved, code) == (want, status), (want, status, log)
        assert fault == (2 if op == 6 and "failed: no host" in calls else 0), log
        if not again: assert after[7] == "null" and after[8] == "0", log
        return op, done
    return None


def main(eboot):
    with replay.tempdir() as tmp:
        engine = "evil/shared/engine/source/engine/platform/web_worker.cpp"
        lib = replay.build("http_wrapper_probe.cpp", tmp, [
            "external_libraries/demonware/http_wrapper.cpp", "../enhanced/external_libraries/demonware/http_wrapper.cpp",
            engine, "../enhanced/" + engine])
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        libc = C.CDLL(None)
        with replay.map_image(eboot) as mem:
            def patch(va, to): mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", to) + b"\xff\xe0"
            for i, va in enumerate(PATCHED): patch(va, lib.probe_fn(i))
            patch(0x012a3a40, lib.probe_fn(50))
            for f, va in LENT.items(): patch(va, C.cast(getattr(libc, f), C.c_void_p).value)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * len(FUNCTIONS))(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                kept = {va: bytes(mem[va:va + 12]) for va in CALLS.get(name, [])}
                for va in kept: patch(va, lib.probe_fn(OWN[va]))
                cases = CASES.get(name, 5000)
                for case in range(cases):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                for va, code in kept.items(): mem[va:va + 12] = code
                seen = {}
                for case in range(cases):
                    if r := check(name, lib.probe_enhanced(which, case).decode()): seen[r] = seen.get(r, 0) + 1
                assert not seen or all(seen.get((op, True), 0) > 50 and seen[op, False] > 50 for op in (1, 2, 3, 4, 6)), seen
                print(f"{name}: {cases} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
