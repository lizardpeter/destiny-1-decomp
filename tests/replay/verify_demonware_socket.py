"""external_libraries/demonware/platform_socket.cpp (DemonWare's datagram and stream sockets, its look-up of names and its
addresses as text) against the original (native replay, replay.py): the same console calls, messages, results and objects
over random states and failures. The enhanced overrides (P0103) call the PC's sockets instead and never the console's; what
they make of each failure is checked against what DemonWare expects for it.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("0123f870", "socket_create"), ("0123fac0", "socket_close"), ("0123faf0", "socket_bind"), ("0123fbc0", "socket_send_to"),
    ("0123fcf0", "socket_receive_from"), ("0123fdf0", "names_open"), ("0123ff10", "names_close"), ("0123ffd0", "names_find"),
    ("01240170", "names_stop"), ("01240180", "socket_set_send_buffer"), ("012401d0", "socket_set_receive_buffer"),
    ("01240240", "address_read"), ("01240270", "address_read_family"), ("012402a0", "address_read_other"),
    ("012402d0", "address_write"), ("01240310", "address_write_family"), ("012a99d0", "stream_create"),
    ("012a9b40", "stream_close"), ("012a9b60", "stream_listen"), ("012a9c80", "stream_connect"), ("012a9da0", "stream_accept"),
    ("012a9e50", "stream_send"), ("012a9f00", "stream_receive"), ("012a9f80", "stream_failed"), ("012aa0a0", "stream_writable"))]
CASES = 5000
PATCHED = [0x012ac340, 0x01228070, 0x0123f1b0, 0x012ac320, 0x012ac330, 0x012ac350, 0x012ac360, 0x012ac3a0, 0x012ac370,
           0x012ac380, 0x012ac390, 0x012ab820, 0x012ac3b0, 0x012ac3c0, 0x012ab8b0, 0x012ac3d0, 0x012ac3e0, 0x012ab900,
           0x012ac3f0, 0x012aa810, 0x012acf50, 0x012acf60, 0x012acf70, 0x012aafd0, 0x012acf80, 0x012acf90, 0x012acfa0,
           0x012acfb0, 0x012acfc0, 0x012acfd0]
CONSOLE = ("name", "log", "socket", "setsock", "getsock", "close", "bind", "sendto", "send ", "recv", "pool", "resolver", "find",
           "stop", "pton", "ntop", "listen", "connect", "accept", "epoll")
ERRORS = ("none would_block under_way interrupted not_a_socket not_allowed invalid closed too_big no_network no_host host_down "
          "reset aborted not_connected connected refused timed_out address_used address_unknown other").split()
# what each call makes of a failure, as the console's version does of the same error's number; -1 for the others
ANY = {"interrupted": -8, "not_a_socket": -10, "would_block": -2}
SEND = ANY | {"invalid": -7, "closed": 0, "too_big": -6, "no_network": -13, "not_connected": -11}
FAILURES = {
    "socket_send_to": SEND | {"not_allowed": -7, "host_down": -5},
    "socket_receive_from": ANY | {"invalid": -7, "not_connected": -11},
    "stream_send": SEND | {"reset": -5},
    "stream_receive": ANY | {"invalid": -5, "aborted": -5},
    "stream_connect": {"interrupted": -8, "not_a_socket": -10, "not_allowed": -7, "invalid": -7, "address_unknown": -7,
                       "would_block": -13, "timed_out": -13, "under_way": -2, "address_used": -4, "connected": 1, "refused": -12},
}
PEER = "01020304"


def check(name, log, theirs, error):
    lines, theirs = log.splitlines(), theirs.splitlines()
    assert not [x for x in lines if x.startswith(CONSOLE)], (name, log)
    s, a, b, port, size, to, host = lines[0].removeprefix("given ").split()
    calls = [x for x in lines if x.startswith("PC")]
    at = next(i for i, x in enumerate(lines) if x.startswith("= "))
    gave = int(lines[at][2:])
    after, other, port_after, ip, family, pad = lines[at + 1].split()[1:]
    before = theirs[-5].split()  # (the original's, for what must not change)
    sent, received = lines[at + 2].split()[1:]
    text = lines[at + 3][5:]
    failed, none = error != "none", int(s) < 0
    def failure(): assert gave == FAILURES[name].get(error, -1), (error, log)
    if name in ("socket_create", "stream_create"):
        assert calls[0] == ("PC open datagrams" if name[:2] == "so" else "PC open stream") and (gave == -1) == failed, log
        if name == "socket_create" and not (failed and len(calls) == 1): assert (len(calls) > 1) == (b == "1"), log
        if len(calls) > 1: assert calls[1].startswith("PC broadcast") and calls[1].endswith(" 1") and (len(calls) == 3) == failed, log
    elif name in ("socket_close", "stream_close"):
        assert calls == ([] if none else [f"PC close {s}"]) and gave == (none or not failed), log
        if name == "socket_close": assert after == (s if none else "-1"), log
    elif none and name.startswith(("socket", "stream")) and "buffer" not in name and name != "stream_failed":
        assert not calls and gave == (0 if name in ("stream_accept", "stream_writable") else -10), log
        if name == "stream_writable": assert other == "-10", log
    elif name == "socket_bind": assert calls == [f"PC bind {s} 00000000 {port}"] and gave == (-1 if failed else 1), log
    elif name == "stream_listen":
        assert calls[0] == f"PC bind {s} 00000000 {port}" and gave == (-1 if failed else 1), log
        assert calls[1:] == [f"PC listen {s} 5"] or (failed and len(calls) == 1), log
    elif name == "socket_send_to":
        assert calls == [f"PC send to {s} 1 {size}", f"PC to {s} {to} {port}"], log
        if failed: failure()
        else: assert gave >= 0, log
    elif name == "socket_receive_from":
        assert calls == [f"PC receive from {s} 1 {size}"], log
        if failed: failure()
        else: assert gave >= 0 and ip == PEER and port_after == "1234", log
        if failed: assert port_after == port and ip != PEER, log
    elif name == "names_open": assert not calls and gave == 0 and other == "0", log
    elif name in ("names_close", "names_stop"): assert not calls, log
    elif name == "names_find":
        assert calls == [f"PC find '{host}'"] and gave == host.startswith("s"), log
        assert (ip == PEER and family == "2") if gave else ip != PEER, log
    elif "buffer" in name: assert calls == [f"PC {name[11:].replace('_', ' ')} {s} {size}"] and gave == (not failed), log
    elif name.startswith("address_read"):
        assert family == (f"{int(port, 16):x}" if name.endswith("family") else "2") and (ip == PEER) == ("'12.34" in calls[0]), log
        assert pad == before[6], (log, theirs)
    elif name.startswith("address_write"): assert calls == [f"PC write {ip} 32"] and gave == 7 and text == "written", log
    elif name == "stream_connect":
        assert calls == [f"PC connect {s} {to} {port}"], log
        if failed: failure()
        else: assert gave == 1, log
    elif name == "stream_accept":
        assert calls == [f"PC accept {s}"] and gave == (not failed), log
        assert (ip, port_after) == (PEER, "1234") and other != "23130" if gave else other == "23130" and port_after == port, log
    elif name in ("stream_send", "stream_receive"):
        assert calls == [f"PC {name[7:]} {s} 1 {size}"], log
        if failed: failure()
        assert (sent, received) == (str(max(gave, 0)) if name == "stream_send" else "0", str(max(gave, 0)) if name != "stream_send" else "0"), log
    elif name == "stream_failed": assert gave == calls[0].endswith(": 2"), log
    elif name == "stream_writable":
        state = int(calls[0][-1])
        assert gave == (state == 1) and other == ("-1" if state == 2 else "1"), log
    else: raise AssertionError(name)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("demonware_socket_probe.cpp", tmp, [
            "external_libraries/demonware/platform_socket.cpp",
            "../enhanced/external_libraries/demonware/platform_socket.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            original = (C.c_uint64 * len(FUNCTIONS))(*(mem.addr + int(va, 16) for _, va, _ in FUNCTIONS))
            for which, (_, _, name) in enumerate(FUNCTIONS):
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                for case in range(CASES):
                    lib.probe_faithful(original, which, case)
                    theirs = lib.probe_log(1).decode()
                    check(name, lib.probe_enhanced(which, case).decode(), theirs, ERRORS[lib.probe_error()])
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
