"""engine/platform/sessions.cpp (the fireteam's session with the console's network, the invitations into one, and the web
request library behind both) against the original (native replay, replay.py): the same calls with the same contents, and
the same globals, over random states and answers. The enhanced overrides (P0102, P0121) ask the port's backend instead and
never reach a request, the library or the console's invitation screen.
"""
import ctypes as C
import re
import struct
import sys

import replay

NAMES = ["session_remove", "session_tick", "session_make", "session_make_abort", "session_update_abort", "session_update",
         "invitations_init", "invitations_shutdown", "invitations_on_event", "invitation_read", "invitations_tick",
         "invitation_check", "invitation_dialog_open", "invitation_dialog_busy", "web_library_init", "web_library_shutdown"]
FUNCTIONS = [("ps4-0133", "002b5ee0", "session_remove"), ("ps4-0133", "002b60f0", "session_tick"),
             ("ps4-0133", "002b65a0", "session_make"), ("ps4-0133", "002b6ac0", "session_make_abort"),
             ("ps4-0133", "002b6d10", "session_update_abort"), ("ps4-0133", "002b7160", "session_update"),
             ("ps4-0133", "002b40d0", "invitations_init"), ("ps4-0133", "002b4360", "invitations_shutdown"),
             ("ps4-0133", "002b4270", "invitations_on_event"), ("ps4-0133", "002b4600", "invitation_read"),
             ("ps4-0133", "002b4420", "invitations_tick"), ("ps4-0133", "002b4af0", "invitation_check"),
             ("ps4-0133", "002b47a0", "invitation_dialog_open"), ("ps4-0133", "002b49b0", "invitation_dialog_busy"),
             ("ps4-0133", "002c0b80", "web_library_init"), ("ps4-0133", "002c0ec0", "web_library_shutdown")]
CASES = 5000
CONSOLE = re.compile(r"^(for|invite for|delete|leave|join|create|update|get|into|size|read session|read invitation|function|pending|"
                     r"started|succeeded|has user|abort|end|request|data request|json|dialog|pool|ssl|http|web \w+ |heap|filter|handle|picture|name|"
                     r"identity|online id)\b")


def field(log, pattern):
    m = re.search(pattern, log, re.M)
    return m.groups() if m and m.re.groups > 1 else m and m[1]


def check_enhanced(name, log, before, seen):
    """What the PC's version must have done, read from its log. seen counts the kinds of cases, so none is missing."""
    lines = log.splitlines()
    assert not any(CONSOLE.match(x) and not x.startswith("web ") for x in lines), log
    has = lambda text: any(x.startswith(text) for x in lines)
    work, request, session, callback, done, done_session, done_error = field(
        log, r"^work (\w+) request (\w+\S*) session (\w+) callback (\d), done (\d) (\w+) (\w+)$")
    told = [x.split()[1:] for x in lines if x.startswith("done ")]
    if name == "session_remove":
        assert has("PC") == (before["online"] and "zero params+50 12 = 0" in lines), log
        if has("PC"):
            seen["asked"] = seen.get("asked", 0) + 1
            assert has("PC leave 'D1B-") and work in "25" and request == "null" and session == before["n"], log
        else:
            seen["nothing"] = seen.get("nothing", 0) + 1
            assert (done_session, done_error) == (before["n"], "0"), log
    elif name == "session_tick":
        state = field(log, r"^PC state (\d)")
        seen[state] = seen.get(state, 0) + 1
        if state == "1":
            assert work != "0", log
        elif state is not None:
            assert work == "0" and request == "null" and callback == "0", log
            made = has("read id 'PC-ID' params+50")
            assert made == (state == "2" and before["work"] == "1") and session == "ffffffff", log
            ok = state == "2" and (not made or before["read id"])
            told_log = field(log, r"^line \w+ '(.*)'$")
            what = ["none", "create", "delete", "update", "join", "leave"][int(before["work"])]
            msi = int(before["session"], 16)
            msi -= (msi >> 31) << 32
            seen["line", ok] = seen.get(("line", ok), 0) + (told_log is not None)
            assert not has("acquire") or has("acquire image+266ef90" if ok else "acquire image+266efa0"), log
            assert ("level 13 2" if ok else "level 13 4") in lines, log
            assert told_log in (None, f"networking:managed_session: [msi {msi}] session operation '{what}' " + (
                "succeeded" if ok else "failed, error=the backend (code=0) sce_result=0x0")), (told_log, msi)
            assert not told or told[-1][1:] == (["1", "0"] if ok else ["0", "ffffffff"]), log
            seen["made", ok] = seen.get(("made", ok), 0) + made
        assert done == "0" and len(told) <= 1, log
    elif name == "session_make":
        asked = [x for x in lines if x.startswith("PC")]
        kind = asked[0].split()[1] if asked else done_error
        seen[kind] = seen.get(kind, 0) + 1
        if asked:
            assert len(asked) == 1 and (asked[0] == "PC host 1" and work == "1" or asked[0].startswith("PC join 'D1B-") and work == "4"), log
            assert request == "null" and session == before["n"], log
            assert "register params+14" in lines or before["kind"] == "2", log
        else:
            assert done_session == before["n"] and done_error in ("0", "ffffffff"), log
            assert (done_error == "0") == (not before["wanted"]), log
        assert ("make keys params+14" in lines) == (before["kind"] != "2" and before["host"]), log
    elif name == "session_make_abort":
        seen[work] = seen.get(work, 0) + 1
        assert has("PC cancel") == (work in "14"), log
    elif name == "session_update_abort":
        assert len(lines) == 5, log
    elif name == "session_update":
        assert len(lines) == 5 and (done_session, done_error) == (before["n"], "0"), log
    elif name == "invitations_init":
        assert re.match(r"global image\+266d6a0 'network_invitation_manager_globals' 3a0 4 (1234|ffffffff) 2 3 19 image\+100c8c0$", lines[0]) and lines[1] == "listen image+2b4270 1000000000 0", log
        assert "dialog 0 0, read 1 0 0, asked 0 0" in log and "from 0, player 0 keys 0" in log, log
    elif name == "invitations_shutdown":
        assert lines[:3] == ["unlisten image+2b4270", "PC find cancel", "global end image+266d6a0"], log
    elif name == "invitations_on_event":
        taken = has("account")
        seen[taken, has("PC find cancel")] = 1
        assert taken == (before["event"] == "24"), log
        if has("PC find cancel"): assert "read 1 " in log, log
        assert ("taken 1" in log) == taken, log
        if taken: assert re.search(r"read \w \w 0, asked 1 [01], taken 1", log), log
    elif name == "invitation_read":
        assert len(field(lines[0], r"^PC find '(\w*)'$")) <= 44 and "read 0 0 1," in log, log
        seen[before["invited"]] = 1
        assert f"found for them 1 from {0 if before['invited'] else 1}, player 0 keys 0" in lines, log
    elif name == "invitations_tick":
        assert lines[0] == "PC invitations", log
        sent = field(log, r"^PC invited\nPC state (\d)$")
        assert (sent is not None) == before["dialog"] and ("event 29" in lines) == (sent == "2"), log
        assert re.search(r"dialog %s %s," % (("0", "1" if sent == "2" else "0") if sent not in (None, "1") else (r"[123]", "0") if sent else ("0", r"[0-3]")), log), log
        seen["sent", sent] = 1
        log = log.replace("PC invited\nPC state", "PC invited", 1)
        found = has("event 25 for ")
        state = field(log, r"^PC state (\d)")
        seen[state, found, has("PC find '")] = 1
        assert not found or state == "2" and has("read id "), log
        looks = before["asked"] and not before["reading"] and "account = 1" in lines
        assert has("PC find '") == looks and ("asked 0 " in log) == (looks or not before["asked"]), log
        if state not in (None, "1"): assert re.search(r"read [123] 0 0,", log), log
        assert found == (state == "2" and before["read id"]), log
    elif name == "invitation_check":
        state = field(log, r"^PC state (\d)")
        seen[state] = seen.get(state, 0) + 1
        if state == "2":
            who = field(log, r"^PC found (\w+)")
            by_name = field(log, r"^found for them \d from (\w+),") == "0"
            seen["by name", by_name] = 1
            if by_name: who = before["by"]
            assert f"make identity invitations+1c8 {who}" in lines and has("read id "), log
            assert before["read id"] == bool(re.search(r"read 1 1 ", log)), log
        elif state not in (None, "1"):
            assert "read 1 0 " in log and not has("make identity"), log
    elif name == "invitation_dialog_open":
        assert len(lines) == 7 and re.match(r"write id params\+50 \w+ 2d$", lines[0]), log
        assert re.match(r"PC invite '[a-z]{1,16}' into 'D1B-\w{8}-0000-0000-0000-000000000001'$", lines[1]) and "dialog 1 0," in log, log
    elif name == "invitation_dialog_busy":
        seen[lines[0]] = 1
        assert len(lines) == 6 and lines[0] == f"= {int(before['dialog'])}", log
    else:
        assert len(lines) == 5, log  # nothing


WANTED = {"session_remove": 2, "session_tick": 5, "session_make": 4, "session_make_abort": 6, "invitations_on_event": 3,
          "invitation_read": 2, "invitations_tick": 10, "invitation_check": 7, "invitation_dialog_busy": 2}


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("sessions_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/sessions.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/sessions.cpp"], trap_native=True)
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = lib.probe_before.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            def patch(tick):
                i, fn = 0, C.c_uint64()
                while va := lib.probe_patch(tick, i, C.byref(fn)):
                    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                    i += 1
            patch(0)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            order = [i for i, n in enumerate(NAMES) if n != "invitations_tick"] + [NAMES.index("invitations_tick")]
            for which in order:
                name = NAMES[which]
                assert FUNCTIONS[which][2] == name
                if name == "invitations_tick": patch(1)  # (the two functions it calls have had their own cases)
                for case in range(CASES):
                    if lib.probe_faithful(mem.addr + int(FUNCTIONS[which][1], 16), which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(errors="replace"), lib.probe_log(0).decode(errors="replace")))
                seen = {}
                for case in range(CASES):
                    log = lib.probe_enhanced(which, case).decode(errors="replace")
                    n, kind, host, online, work, session, event, asked, reading, dialog, invited, by, read = lib.probe_before().decode().split()
                    check_enhanced(name, log, {"n": n, "kind": kind, "host": host != "0", "read id": read == "1", "work": work, "session": session,
                                               "event": event, "asked": asked != "0", "reading": reading != "0", "online": online != "0",
                                               "dialog": dialog != "0", "invited": invited != "0", "by": by, "wanted": online != "0" and kind in "02"}, seen)
                assert len(seen) >= WANTED.get(name, 0), (name, seen)
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
