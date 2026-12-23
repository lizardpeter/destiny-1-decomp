"""engine/platform/player_identity.cpp (who plays, asked of the console's online library) against the original (native
replay, replay.py): the same calls, users, sign-on client and globals over random states and answers. The enhanced
overrides (P0101) take the player from the PC and never reach the console's library.
"""
import ctypes as C
import os
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00245f30", "platform_users_init"), ("ps4-0133", "00246060", "platform_users_event"),
             ("ps4-0133", "00246560", "platform_users_shutdown"), ("ps4-0133", "002467a0", "platform_users_update"),
             ("ps4-0133", "002472d0", "platform_user_check_plus"), ("ps4-0133", "00247340", "platform_user_offer_plus"),
             ("ps4-0133", "002473e0", "platform_user_in_japan"), ("ps4-0133", "00247470", "online_needs_update"),
             ("ps4-0133", "00247530", "online_availability_known"), ("ps4-0133", "00247570", "online_player_known"),
             ("ps4-0133", "00247f60", "platform_user_check_rights"), ("ps4-0133", "002a6a00", "security_request_enter")]
CASES = 20000
PATCHED = [0x000697a0, 0x000694d0, 0x012aa7d0, 0x012aa7e0, 0x000e4a10, 0x01008290, 0x000e4aa0, 0x000e4d70, 0x002e9160,
           0x012aac40, 0x012aac50, 0x012ab560, 0x012ab590, 0x012ab5a0, 0x012ab5d0, 0x012aac60, 0x012ab5b0, 0x012ab5c0,
           0x012ab5e0, 0x012ab5f0, 0x012ab610, 0x012ab600, 0x002483e0, 0x002b8580, 0x002b82d0, 0x00248350, 0x0023afb0,
           0x00246340, 0x002465b0, 0x002466a0, 0x002479e0, 0x00247d80, 0x00247e50, 0x002459d0, 0x002470a0, 0x00059550,
           0x002946c0, 0x002946f0, 0x000652b0, 0x00064f00, 0x012aa830, 0x0122a7d0, 0x002447a0, 0x0122b720]


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("player_identity_probe.cpp", tmp, [
            "evil/shared/engine/source/engine/platform/player_identity.cpp",
            "../enhanced/evil/shared/engine/source/engine/platform/player_identity.cpp"], trap_native=True)
        lib.probe_fn.restype = C.c_uint64
        lib.probe_faithful.argtypes = [C.POINTER(C.c_uint64), C.c_int, C.c_uint64]
        lib.probe_enhanced.argtypes = [C.c_int, C.c_uint64]
        lib.probe_enhanced.restype = lib.probe_log.restype = C.c_char_p
        for env, online in (({}, 0), ({"D1_BACKEND": "127.0.0.1"}, 1), ({"D1_NET": "link"}, 1), ({"D1_NET": "off"}, 0)):
            child = os.fork()
            if not child:
                for name in ("D1_BACKEND", "D1_NET"): os.environ.pop(name, None)
                os.environ.update(env)
                os._exit(lib.probe_online())
            assert os.waitstatus_to_exitcode(os.waitpid(child, 0)[1]) == online, env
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
                    logs.add(hash(lib.probe_log(0)))
                for case in range(CASES):
                    wrong = lib.probe_enhanced(which, case).decode()
                    log = lib.probe_log(0).decode()
                    assert not wrong and "console: " not in log, (name, case, wrong, log)
                print(f"{name}: {CASES} cases identical ({len(logs)} different), enhanced checked", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
