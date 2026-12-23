"""engine/platform/socket.cpp (the engine's sockets and transport endpoints) against the original (native replay,
replay.py): the same console calls with the same arguments, results, endpoints and addresses over random states and
failures. The enhanced overrides (P0103) call the PC's sockets instead and never the console's; what they give and what
they make of each failure is checked against what the engine expects.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0009b260", "socket_address_init"), ("ps4-0133", "000a0270", "socket_failure"),
             ("ps4-0133", "000a0310", "socket_open"), ("ps4-0133", "000a0340", "socket_send"),
             ("ps4-0133", "000a0350", "socket_send_parts"), ("ps4-0133", "000a0400", "socket_receive"),
             ("ps4-0133", "000a0410", "socket_stop_receiving"), ("ps4-0133", "000a0420", "socket_close"),
             ("ps4-0133", "000a0450", "socket_receive_from"), ("ps4-0133", "000a04d0", "socket_accept"),
             ("ps4-0133", "000a0530", "socket_listen"), ("ps4-0133", "000a0540", "socket_connect"),
             ("ps4-0133", "000a0570", "socket_bind"), ("ps4-0133", "000a0650", "socket_bound_to"),
             ("ps4-0133", "000a06b0", "socket_set_blocking"), ("ps4-0133", "000a0700", "socket_set_not_blocking"),
             ("ps4-0133", "000a0a10", "socket_statistics"), ("ps4-0133", "000a05f0", "socket_send_to"),
             ("ps4-0133", "002e6790", "endpoint_send_to"), ("ps4-0133", "002e6910", "endpoint_set_option"),
             ("ps4-0133", "002e6a70", "endpoint_bind"), ("ps4-0133", "002e6ce0", "endpoint_connect"),
             ("ps4-0133", "002e7410", "endpoints_wait"), ("ps4-0133", "002e77a0", "endpoint_has_data"),
             ("ps4-0133", "002e78c0", "endpoint_check_connection")]
CASES = 5000
PATCHED = [0x012aaeb0, 0x012aafc0, 0x012aafd0, 0x012aafe0, 0x012aaff0, 0x012ab000, 0x012ab010, 0x012ab020, 0x012ab030,
           0x012ab040, 0x012ab050, 0x012ab060, 0x012ab070, 0x012ab080, 0x012ab090, 0x012ab0a0, 0x012ab0b0, 0x012ab0c0,
           0x002e6bb0, 0x002e5150, 0x002e5210]
CONSOLE = ("socket ", "send", "recv", "shutdown", "close", "select", "accept", "listen", "connect", "bind", "getsock",
           "setsock", "info")
ERRORS = ("none would_block under_way interrupted not_a_socket not_allowed invalid closed too_big no_network no_host host_down "
          "reset aborted not_connected connected refused timed_out address_used address_unknown other").split()
FAILURE = {"would_block": 0, "under_way": 0, "no_host": 1, "reset": 2, "refused": 3, "no_network": 4, "timed_out": 5}
ENDPOINT_FAILURE = {"would_block": -2, "under_way": -2, "no_host": -1}


def pc_address(ip, port):
    return " ".join(f"{b:02x}" for b in struct.pack("<H", 2) + struct.pack(">HI", port, ip) + bytes(8))


def check(name, log, theirs, error, case):
    lines, theirs = log.splitlines(), theirs.splitlines()
    engine = [x for x in lines if x.startswith(CONSOLE) and not x.startswith("socket address")]
    assert not engine, (name, case, log)
    calls = [x for x in lines if x.startswith("PC")]
    at = next(i for i, x in enumerate(lines) if x.startswith("= "))
    gave = int(lines[at][2:])
    told, flags = lines[at + 1].split()[1], int(lines[at + 2].split()[3], 16)
    socket = int(lines[at + 2].split()[1])
    ip, port, kind = lines[at + 3].split()[1:]
    port, kind = int(port), int(kind)
    address = lines[at + 5].removeprefix("socket address ")
    raw = bytes.fromhex(address.replace(" ", ""))
    failed = error != "none"
    sent_to = f"{struct.unpack('>I', raw[4:8])[0]:x}:{struct.unpack('>H', raw[2:4])[0]}"
    same = {"send": "PC send", "recv": "PC receive", "recvfrom": "PC receive from", "sendto": "PC send to"}.get(theirs[0].split()[0])
    if same and not name.startswith("endpoint"):  # the socket, whose memory and how much
        assert calls[0] == f"{same} {' '.join(theirs[0].split()[1:4])}", (theirs[0], log)
    if name == "socket_send_parts": assert lines[1:at] == theirs[1:at] and calls[0].split()[3:] == [theirs[0].split()[1] + ",", str(at - 1)], (theirs, log)
    if name == "socket_address_init": assert address == pc_address(0, 0) and not calls, log
    elif name == "socket_failure": assert gave == FAILURE.get(error, 7), (error, log)
    elif name == "socket_open": assert calls == ["PC open stream" if lines[0] == "asked 0" else "PC open datagrams"] and (gave == -1) == failed, log
    elif name in ("socket_send", "socket_receive", "socket_send_parts", "socket_accept", "socket_receive_from"):
        assert len(calls) == 1 and (gave == -1) == failed and (gave >= 0) != failed, log
        if name in ("socket_accept", "socket_receive_from"): assert (address == pc_address(0x01020304, 5060)) != failed, log
    elif name in ("socket_stop_receiving", "socket_close", "socket_listen", "socket_set_blocking", "socket_set_not_blocking"):
        assert len(calls) == 1 and gave == -failed, log
        if "blocking" in name: assert calls[0].endswith(" 0" if "not" in name else " 1"), log
    elif name == "socket_bind": assert calls[0].endswith(sent_to) and gave == -failed, log
    elif name == "socket_bound_to": assert gave == -failed and (address == pc_address(0x01020304, 5060)) != failed, log
    elif name == "socket_send_to": assert calls[1].endswith(sent_to) and (gave == -1) == failed, log
    elif name == "socket_statistics": assert gave == 0 and not calls and set(lines[at + 6].split()[1:]) == {"00"}, log
    elif name == "endpoint_send_to":
        if kind not in (4, -3): assert gave == -4 and not calls, log
        else:
            assert calls[1] == f"PC to {socket} {ip}:{port}", log
            if failed: assert gave == ENDPOINT_FAILURE.get(error, -4), (error, log)
            else: assert gave >= 0, log
    elif name == "endpoint_set_option":
        asked = int(lines[0].split()[1])
        call = {2: "PC broadcast", 3: "PC send buffer", 4: "PC receive buffer", 5: "PC no delay"}.get(asked)
        if socket == -1 or asked > 6: assert gave == 0 and not calls, log
        elif call: assert len(calls) == 1 and calls[0].startswith(f"{call} {socket} ") and gave == (not failed), log
        else: assert gave == 1 and not calls, log
        if call and calls:
            value = lines[0].split()[2]
            assert calls[0].split()[-1] == (value if asked in (3, 4) else str(int(value != "0"))), log
    elif name in ("endpoint_bind", "endpoint_connect"):
        if kind not in (4, -3): assert gave == 0 and lines[0].startswith("="), log
        elif lines[0] == "open 0" or lines[1] == "blocking 0: 0": assert gave == 0 and not calls, log
        else:
            assert len(calls) == 1 and calls[0] == f"PC {name[9:]} {socket} {ip}:{port}", log
            if name == "endpoint_connect":
                assert lines[1] == "blocking 0: 1" and gave == (not failed or error == "under_way"), (error, log)
                assert failed or flags & 0x21 == 0x21, log
            else: assert gave == (not failed), log
    elif name == "endpoints_wait":
        ms, sockets = lines[0].split()[1], lines[0].split()[3:]
        if not sockets: assert gave == -4 and not calls, log
        else:
            assert calls == [f"PC wait {len(sockets)}, {ms} ms"] and [x.strip() for x in lines[2:at]] == sockets, log
            assert gave == -4 if failed else 0 <= gave <= len(sockets), log
    elif name == "endpoint_has_data":
        if socket == -1: assert gave == 0 and not calls, log
        elif flags & 8: assert gave == flags >> 2 & 1 and not calls, log
        else: assert calls == [f"PC has data {socket}"], log
    elif name == "endpoint_check_connection":
        if socket == -1: assert gave == 0 and not calls and told == "77", log
        else:
            state = int(calls[0][-1])
            assert gave == (state != 2) and told == ("1" if state == 1 else "77"), log
            assert state != 1 or flags & 0x21 == 0x21, log


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("socket_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/socket.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/socket.cpp"], trap_native=True)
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
                logs = set()
                for case in range(CASES):
                    if lib.probe_faithful(original, which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    logs.add(re.sub(r"rest.*", "", lib.probe_log(0).decode()))
                if name == "socket_connect":  # only endpoint_connect calls it, whose override does not
                    print(f"{name}: {CASES} cases identical ({len(logs)} different)", flush=True)
                    continue
                for case in range(CASES):
                    lib.probe_faithful(original, which, case)
                    theirs = lib.probe_log(1).decode()
                    check(name, lib.probe_enhanced(which, case).decode(), theirs, ERRORS[lib.probe_error()], case)
                print(f"{name}: {CASES} cases identical ({len(logs)} different), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
