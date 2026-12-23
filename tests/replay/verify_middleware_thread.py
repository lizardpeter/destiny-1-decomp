"""The threading of CRIWARE (external_libraries/cri/platform_thread.cpp) and the lock of NP Toolkit's results (external_libraries/np_toolkit/
future_lock.cpp) against the original (native replay, replay.py): the same console calls, messages, results and objects over
random states and failures. The enhanced overrides (P0118) make the PC's calls and never the console's; each one's are
checked, with what it leaves in the objects.
"""
import ctypes as C
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", va, name) for va, name in (
    ("00e59150", "mutex_create"), ("00e59260", "mutex_destroy"), ("00e592a0", "mutex_lock"), ("00e592d0", "mutex_unlock"),
    ("00ffe380", "event_create"), ("00ffe420", "event_destroy"), ("00ffe480", "event_wait"), ("00ffe500", "event_set"),
    ("00ffe590", "thread_create"), ("00ffe7b0", "thread_destroy"), ("00ffe820", "thread_set_priority"),
    ("00ffe860", "thread_priority"), ("00ffe8c0", "thread_set_cores"),
    ("00fd7db0", "signal_create"), ("00fd7e70", "signal_destroy"), ("00fd7ec0", "signal_one"), ("00fd7ed0", "signal_all"),
    ("00fd7ee0", "signal_wait"), ("00fd8140", "future_wait"), ("00fd82d0", "lock_create"), ("00fd8310", "lock_destroy"),
    ("00fd8350", "lock_take"), ("00fd8380", "lock_leave"), ("00fd83b0", "lock_try"))]
CASES = 4000
# the functions the probe's table stands in for, in its order
PATCHED = [0x012ab2c0, 0x012abed0, 0x012ab2d0, 0x012ab130, 0x012ab2e0, 0x012ab2f0, 0x012ab110, 0x012ab120, 0x012ab300,
           0x012ac0f0, 0x012abf30, 0x012ac100, 0x012abf40, 0x012abf50, 0x012acf30, 0x012ac120, 0x012abf60,
           0x012ab3f0, 0x012abf70, 0x012ab400, 0x012ab410, 0x012ab420, 0x012abf80, 0x012abf90, 0x012abfa0, 0x012ab430, 0x012ab440,
           0x012ab450, 0x012ab3c0, 0x012acf40, 0x012ab470, 0x012ab3b0, 0x00e58390, 0x00e58290, 0x00e59130]
START = 0x800000000 + 0x00ffe910


def check(name, log, before, fails):
    lines = log.splitlines()
    room, size, stack, number, named, own, wanted, handle, rooms, priority, argument = lines[0].removeprefix("given ").split()
    room, size, stack, number, wanted, handle = int(room, 16) - 0x100, int(size), int(stack), int(number), int(wanted), int(handle, 16)
    calls, gave = [x for x in lines[1:-3]], int(lines[-3][2:], 16)
    old, others = before.split("|")
    old = b"".join(struct.pack("<Q", int(x, 16)) for x in old.split())
    now = b"".join(struct.pack("<Q", int(x, 16)) for x in lines[-2].split()[1:])
    place = (room + 7) // 8 * 8
    def made(fields):  # the room cleared, but for the fields
        want = bytearray(old)
        want[room:room + size] = bytes(size)
        for at, v in fields: want[place + at:place + at + 8] = struct.pack("<Q", v)
        assert now == bytes(want), log
    assert lines[-1] == others, log
    if name in ("mutex_create", "event_create"):
        assert calls == [{"mutex_create": "PC mutex 1 1", "event_create": "PC event 0"}[name]] and gave == 0x100 + place, log
        return made([(0, 0x7010)])
    if name == "thread_create":
        bad = wanted and not 0x100 <= wanted < 0x300
        assert bool(calls) != bool(bad), log
        if bad:
            assert gave == 0 and now == old, log
            return "refused"
        label = "'a name'" if named == "named" else "'CriThread'"
        priority = wanted or own
        want = f"PC thread {START:x} {0x100 + place:x} {max(stack, 0):x} 0 {priority} 0 {label} {0x100 + place:x} 1"
        assert calls == [want] and gave == (0 if fails else 0x100 + place), log
        made([(0, 0 if fails else 0x7010), (8, 0x1111), (16, int(argument, 16))])
        return "its own" if wanted else "its maker's"
    h = f"{handle:x}"
    want = {"mutex_destroy": "PC mutex end " + h, "mutex_lock": "PC lock " + h, "mutex_unlock": "PC unlock " + h,
            "event_destroy": "PC event end " + h, "event_wait": f"PC event wait {h} 1 22 0", "event_set": f"PC event set {h} 1",
            "thread_destroy": f"PC join {h} 0", "thread_priority": "PC priority " + h, "future_wait": "PC sleep 100",
            "thread_set_priority": f"PC set priority {h} {number}" if 0x100 <= number < 0x300 else None}.get(name)
    assert calls == ([want] if want else []), log
    assert gave == {"thread_priority": 512, "thread_set_cores": 1, "signal_wait": 0x80552cec}.get(name, 0), log
    cleared = {"mutex_destroy": 8, "event_destroy": 24, "thread_destroy": 24}.get(name, 0)
    assert now == old[:8] + bytes(cleared) + old[8 + cleared:], log


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("middleware_thread_probe.cpp", tmp, [
            x + f for f in ("cri/platform_thread.cpp", "np_toolkit/future_lock.cpp")
            for x in ("external_libraries/", "../enhanced/external_libraries/")], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_int, C.c_uint64, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64, C.c_int]
        lib.probe_before.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_before.restype = lib.probe_log.restype = C.c_char_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            for which, (_, va, name) in enumerate(FUNCTIONS):
                original, seen = mem.addr + int(va, 16), set()
                for case in range(CASES):
                    said = lib.probe_faithful(which, case, original)
                    assert not said, (name, case, lib.probe_log(0).decode(), lib.probe_log(1).decode())
                    before = lib.probe_before(which, case).decode()
                    seen.add(check(name, lib.probe_enhanced(which, case, case % 4 == 0).decode(), before, case % 4 == 0))
                if name == "thread_create": assert seen == {"refused", "its maker's", "its own"}, seen
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
