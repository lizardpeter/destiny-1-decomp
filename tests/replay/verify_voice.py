"""engine/platform/voice.cpp (the voice engine on the console's voice library) against the original (native replay,
replay.py): the same calls, talkers, ports and samples over random states; the engine's small helpers run as they are in
the image. The enhanced overrides (P0098) are checked by meaning against the PC's voice chat (native_voice.h): they never
reach the console's library, its ports, the lock or the thread.
"""
import ctypes as C
import struct
import sys

import replay

NAMES = [("00b48280", "voice_open"), ("00b489b0", "voice_close"), ("00b48ea0", "voice_tick"), ("00b48f80", "voice_local_join"),
         ("00b49040", "voice_local_leave"), ("00b490d0", "voice_local_channel"), ("00b49210", "voice_local_unmute"),
         ("00b49290", "voice_local_mute"), ("00b49310", "voice_packets"), ("00b49550", "voice_talker_leave"),
         ("00b49640", "voice_talker_mute"), ("00b496e0", "voice_packet"), ("00b499a0", "voice_local_speaks"),
         ("00b49ab0", "voice_ring_read"), ("00b49c00", "voice_talker_quiet")]
FUNCTIONS = [("ps4-0133", va, name) for va, name in NAMES]
CASES = 6000
PATCHED = [0x0023e010, 0x012aa980, 0x012aa7c0, 0x0023e240, 0x000f2c60, 0x000f2dc0, 0x00b48410, 0x000694d0, 0x000f83a0, 0x000f83f0,
           0x000ad9f0, 0x012abc30, 0x012abc40, 0x012abc50, 0x012abc60, 0x012abc70, 0x012abc80, 0x012abc90, 0x012abca0, 0x012abcb0,
           0x012abcc0, 0x012abcd0, 0x012abce0, 0x012abcf0, 0x012abd00, 0x012abd10, 0x012abd20, 0x012abd30, 0x012abd40, 0x012abd50]


def lost(due, number):
    """Frames missing before `number`; None: it comes too late."""
    if due == 0xffff: return 0
    ahead = ((number - due + 0x400) & 0x7ff) - 0x400
    return ahead if ahead >= 0 else None if ahead >= -16 else 0


def check(name, log, out):
    lines = log.splitlines()
    calls, (result, _, was, now) = lines[:-4], lines[-4:]
    assert not any(x.startswith(("SCE", "lock", "unlock", "thread", "begin", "now", "pad")) for x in calls), log
    word = result.split()
    answer, is_open = int(word[1]), int(word[3])
    was, now = [float(x) for x in was.split()], [float(x) for x in now.split()]
    (opened, user, local, flags, number, slot, t_flags, t_next, quiet, p_number, p_size, in_mix, no_headset, others, to_quiet, room) = was
    (n_user, n_flags, n_number, g_user, g_talker, microphone, n_quiet, n_t_flags, n_t_next, local_id, frames) = now
    slot = int(slot)
    player = opened and user == local
    if name == "voice_open":
        assert calls[0].startswith("arena image+282ee90 'voice engine orbis internal' 18c 4") and calls[1] == "set data+0 0 18c", log
        assert calls[2:] == ["PC start"] and is_open == 1 and (g_user, g_talker, n_user) == (-1, -1, -1), log
    elif name == "voice_close":
        assert calls == (["PC stop 1", "arena end image+282ee90"] if opened else []) and is_open == 0, log
    elif name == "voice_tick":
        assert calls == ([f"PC tick {int(others > 0)}"] if opened else []) and (not opened or microphone == slot % 2), log
    elif name == "voice_local_join":
        ok = opened and local == -1
        assert answer == ok and calls == ([f"PC send {int(not int(flags) & 1)}"] if ok else []), log
        if ok: assert (n_user, n_number, g_user, g_talker) == (user, 0, 0, local_id) and int(n_flags) == int(flags) | 2, log
    elif name == "voice_local_leave":
        assert answer == bool(player) and calls == (["PC send 0"] if player else []), log
        if player: assert (n_user, n_number, n_flags, g_talker) == (-1, 0xffff, 0, -1), log
    elif name == "voice_local_channel":
        assert answer == 0 and calls == (["PC silence -1"] if player else []), log
    elif name in ("voice_local_unmute", "voice_local_mute"):
        mute = name.endswith("_mute")
        assert answer == bool(player) and calls == ([f"PC send {int(not mute)}"] if player else []), log
        assert n_number == number and int(n_flags) == ((int(flags) & ~1 | mute) if player else flags), log
    elif name == "voice_packets":
        if not player or int(flags) & 1:
            assert answer == 0 and not calls and word[5] == "1234", log
        else:
            sizes = [int(x.split()[2], 16) for x in calls]
            sent = [s for s in sizes if s]
            assert len(sizes) == min(len(sent) + 1, 10, room // 0x15) and all(sizes[:-1]), log
            assert answer == 1 and int(word[5], 16) == len(sent) * 0x15 and int(word[7], 16) == len(sent), log
            for i, size in enumerate(sent):
                header, = struct.unpack_from("<H", out, i * 0x15)
                assert header == ((int(number) + i & 0x7ff) << 5 | size), log
                assert out[i * 0x15 + 2:(i + 1) * 0x15] == bytes([0x40 + size] * size + [0] * (19 - size)), log
            assert n_number == (int(number) + len(sent) & 0x7ff if sent else number), log
    elif name == "voice_talker_leave":
        assert answer == opened and calls == ([f"PC silence {slot}"] if opened else []), log
        if opened: assert (n_quiet, n_t_flags, n_t_next) == (0, 0, 0xffff), log
    elif name == "voice_talker_mute":
        assert answer == opened and calls == ([f"PC silence {slot}"] if opened else []), log
        assert int(n_t_flags) == (int(t_flags) | 1 if opened else t_flags), log
    elif name == "voice_packet":
        missing = lost(int(t_next), int(p_number))
        if opened and int(t_flags) & 3 == 2 and 0 < p_size <= 19 and missing is not None:
            assert calls == [f"PC hear {slot} record+2 {int(p_size):x} lost {missing} gain {1 - quiet:.2f} {int(not no_headset)} {int(in_mix)}"], log
            assert answer == 1 and n_t_next == int(p_number) + 1 & 0x7ff, log
            return ("heard", missing)
        assert answer == 0 and not calls and n_t_next == t_next, log
        return "dropped"
    elif name == "voice_local_speaks":
        assert not calls and answer == bool(player and slot % 2), log
    elif name == "voice_ring_read":
        asked = [x for x in calls if x.startswith("PC mix")]
        got = int(word[7], 16)
        assert answer == 1 and len(calls) == len(asked) <= 1, log
        if asked: assert asked[0] == f"PC mix {slot} heard+0 {int(frames):x}" and got == (0 if slot % 2 else frames), log
        else: assert got == 0, log
    elif name == "voice_talker_quiet":
        change = opened and quiet != to_quiet
        assert calls == ([f"PC gain {slot} {1 - to_quiet:.2f}"] if change else []) and n_quiet == (to_quiet if opened else quiet), log
    return None


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("voice_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/voice.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/voice.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_uint64, C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        lib.probe_out.restype = C.c_void_p
        with replay.map_image(eboot) as mem:
            for i, va in enumerate(PATCHED):
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_fn(i)) + b"\xff\xe0"
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            for which, (va, name) in enumerate(NAMES):
                seen = set()
                for case in range(CASES):
                    if lib.probe_faithful(int(va, 16), which, case):
                        raise AssertionError((name, case, lib.probe_log(1).decode(), lib.probe_log(0).decode()))
                    seen.add(lib.probe_log(1).decode())
                assert len(seen) > (100 if which > 1 else 10), (name, len(seen))
                kinds = set()
                for case in range(CASES):
                    log = lib.probe_enhanced(int(va, 16), which, case).decode()
                    kinds.add(check(name, log, C.string_at(lib.probe_out(), 0x400)))
                if name == "voice_packet": assert {"dropped", ("heard", 0), ("heard", 1), ("heard", 9), ("heard", 1023)} <= kinds, kinds
                print(f"{name}: {CASES} cases identical, enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
