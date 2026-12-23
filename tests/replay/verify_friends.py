"""engine/platform/friends.cpp (the player's friends, presence and players' names through Sony's NP Toolkit) against the
original (native replay, replay.py): the same calls with the same contents, and the same globals, over random states and
answers. The enhanced overrides (P0106) ask the port's backend instead and never reach the toolkit or its tasks.
"""
import ctypes as C
import re
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "002b8960", "friends_platform_init"), ("ps4-0133", "002b8aa0", "friends_platform_shutdown"),
             ("ps4-0133", "002b8b30", "friends_platform_tick"), ("ps4-0133", "002b8c40", "presence_show"),
             ("ps4-0133", "002b8f60", "friends_ask"), ("ps4-0133", "002b96b0", "friends_listed"),
             ("ps4-0133", "002b97e0", "friends_in_game_listed"), ("ps4-0133", "002bb8b0", "names_shutdown"),
             ("ps4-0133", "002bb9b0", "names_tick"), ("ps4-0133", "002bc0f0", "name_ask")]
CASES = 4000
CONSOLE = ("construct", "listen", "unlisten", "running", "wait", "start", "succeeded", "answered", "user", "show", "string",
           "delete", "compare", "LISTED", "IN GAME", "unknown")
STATE = re.compile(r"^query (\w+) count (\d+) for (\d), shown (\w+) (\w+) (\w+) for (\d) player (\d) data (\d), global (\S+)$", re.M)
QUEUE = re.compile(r"^names \w+, first (\d+) count (\d+), last (\d) (\d)$", re.M)
FRIEND = re.compile(r"^friend \d+ '(.*)' '(.*)' state (\d) presence (\S+) (\w+) (\w+)$")


def check_enhanced(name, log, before, lib, seen):
    lines = log.splitlines()
    assert not any(x.startswith(CONSOLE) for x in lines), log
    query, count, asked, is_shown, showing, status, shown_for, player, data, there = STATE.search(log).groups()
    old = STATE.search(before).groups()
    first, waiting, last_account, last_player = QUEUE.search(log).groups()
    old_first, old_waiting = (int(x) for x in QUEUE.search(before).groups()[:2])
    pc = [x for x in lines if x.startswith("PC")]
    if name == "friends_platform_init":
        made = there != "null"
        seen[made] = 1
        assert lines[0].startswith("arena ffff 1 ") and "'Networking Platform Friends' image+266f3d2" in lines[0], log
        assert not made or lib.probe_rows() == 2001, (lib.probe_rows(), log)
    elif name == "friends_platform_shutdown":
        assert lines[0].startswith("arena end ") and there == "null" and not pc, log
    elif name == "friends_platform_tick":
        assert any(x.startswith("PC shown") for x in pc) == (old[4] != "0"), log
        assert any(x.startswith("PC friends") for x in pc) == (old[0] == "1"), log
        for x in pc:
            what, state = x.split()[1:3]
            if what == "shown":
                seen[what, state] = 1
                assert (is_shown, showing, status) == {"2": ("1", "0", "0"), "3": (old[3], "0", old[5])}.get(state, old[3:6]), (before, log)
                assert ("no player friends+2b130" in lines) == (state == "3"), log
            if what == "friends":
                seen[what, state] = 1
                assert query == {"1": "1", "2": "3"}.get(state, "4"), log
        got = [x for x in pc if x.startswith("PC friend ")]
        if got:
            seen["friends", len(got)] = 1
            rows = [FRIEND.match(x).groups() for x in lines if x.startswith("friend ")]
            assert int(count) == (2000 if len(got) == 8 else len(got)) and len(rows) == len(got), log
            for x, (who, shown, state, _, size, held) in zip(got, rows):
                _, _, _, name_, _, online, presence = x.split()
                assert who == shown == name_.strip("'") and state == ("2" if online == "1" else "0"), (x, log)
                assert (size == "0") == (online == "0" or presence == "cbf29ce484222325") and (online == "0" or held == presence), (x, log)
        if not any(x.startswith("PC friends 2") for x in pc): assert count == old[1], log
    elif name == "presence_show":
        sent = [x for x in pc if x.startswith("PC show ")]
        known = any(x.startswith("same ") for x in lines)
        seen[bool(sent), known] = 1
        assert shown_for == "1" and known == any(re.match(r"has id \w+ = 1", x) for x in lines), log
        assert bool(sent) == (known and "given 1" in lines and "0" in (old[7], old[8])), (before, log)
        if not known: assert (is_shown, showing) == ("0", "0") and not sent, log
        elif sent: assert (is_shown, showing, player, data, status) == ("0", "1", "1", "1", old[5]), log
        else: assert (is_shown, showing, player, status) == ("1", "0", "1", "0"), log
    elif name == "friends_ask":
        assert pc == ["PC ask"] and (query, count, asked) == ("1", "0", "1"), log
    elif name == "names_shutdown":
        assert (first, waiting) == ("0", "0") and not pc, log
    elif name == "names_tick":
        known = [x for x in lines if x.startswith("known ")]
        assert len(known) == old_waiting and int(first) == (old_first + old_waiting) % 0x6e, log
        assert all(re.fullmatch(r"known \w+ \w+ 'player(\d{1,5}|\d{10})' ''", x) for x in known), log
        assert int(waiting) == lines.count("again"), log
        seen[int(waiting) > 0] = 1
    elif name == "name_ask":
        added = int(waiting) - old_waiting
        seen[added, old_waiting == 0x6e] = 1
        assert first == str(old_first) and (added == 0 or added == 1 and (last_account, last_player) == ("1", "1")), log
        assert added == (any(re.match(r"has id \w+ = 1", x) for x in lines) and old_waiting < 0x6e), log


WANTED = {"friends_platform_init": 2, "friends_platform_tick": 14, "presence_show": 3, "names_tick": 2, "name_ask": 3}


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("friends_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/friends.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/friends.cpp"], trap_native=True)
        lib.probe_patch.restype = C.c_uint32
        lib.probe_patch.argtypes = [C.c_int, C.c_int, C.POINTER(C.c_uint64)]
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        lib.probe_rows.restype = C.c_uint64
        with replay.map_image(eboot) as mem:
            def patch(tick):
                i, fn = 0, C.c_uint64()
                while va := lib.probe_patch(tick, i, C.byref(fn)):
                    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", fn.value) + b"\xff\xe0"
                    i += 1
            patch(0)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            text = lambda b: b.decode(errors="replace")
            for which, (_, va, name) in sorted(enumerate(FUNCTIONS), key=lambda x: x[1][2] == "friends_platform_tick"):
                if name == "friends_platform_tick": patch(1)  # (the two functions it calls have had their own cases)
                for case in range(CASES):
                    if lib.probe_faithful(mem.addr + int(va, 16), which, case):
                        raise AssertionError((name, case, text(lib.probe_log(1)), text(lib.probe_log(0))))
                seen, checked = {}, False
                for case in range(CASES):
                    log = lib.probe_enhanced(which, case)
                    if log is None: break  # (reached only from the functions that are replaced)
                    checked = True
                    check_enhanced(name, text(log), text(lib.probe_log(1)), lib, seen)
                assert len(seen) >= WANTED.get(name, 0), (name, seen)
                print(f"{name}: {CASES} cases identical{', enhanced checked' if checked else ''}", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
