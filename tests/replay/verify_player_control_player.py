"""omaha/player_control/player_control_player.cpp against the original (native replay, replay.py).

Every callee of player_control_update_player (0091b500) is hooked to a recorder in the probe (including the
fmodf, atan2f and _FSin import slots); the player-control globals pointer, the object-definition and object
tables, the two runtime vector constants and the stack-guard slot point at probe values. Each case randomises
the input abstraction state (all four players, stick look and per-frame look), the probe memory (units, zoom
levels, kick state, curve records, friction tuning, platforms) and the arguments (dt, f2, slot, player 0-4).
Both sides must make the same calls with the same arguments in the same order and leave the same bytes in
the probe memory, the action and the abstraction state.

B0007: in per-frame look mode the original's weapon sway reads a local it never wrote; the reconstruction uses
0. Per-frame cases therefore run with the sway off (00743be0 reports no sway).
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "0091b500", "player_control_update_player")]
HOOKS = [0x9230f0, 0x928520, 0x926320, 0x0aa520, 0x0aa760, 0x920990, 0x239650, 0x0014d0, 0x900ad0, 0x743be0,
         0x091690, 0xbd3a50, 0xbd3740, 0xbd3540, 0xbc9890, 0xbc9960, 0xbd36a0, 0x0915e0, 0x0915f0, 0x091710,
         0xbc99e0, 0x928590, 0x91da30, 0x526f80, 0x928560, 0x591b30, 0x928670, 0x91acb0, 0x91abd0, 0x0ab190,
         0x8e3ae0, 0x8e3b10, 0x958d30, 0x959fc0, 0x9299b0, 0x3f6ff0, 0x920b90, 0x914460, 0x090ae0, 0x8e7990,
         0x901580, 0x6167a0, 0xbcf9e0, 0x0ab3c0, 0x6ed8f0, 0x6ed9f0, 0x102980, 0xbcead0, 0x090760, 0x0a7520,
         0x0a7d00, 0x0a8030, 0x090bc0]
SLOTS = [0x01a20a08, 0x01a20500, 0x01a20258]  # fmodf, atan2f, _FSin
ABSTRACTION, ABS_SIZE = 0x0273ed40, 0xec0
PLAYERS = 0x0273efe0
CASES = 3000


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("player_control_player_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/player_control/player_control_player.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "pcg", "defs", "objs"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_log.restype = C.c_uint32
        sig = [C.c_float, C.c_float, C.c_int32, C.c_uint32, C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon.argtypes = sig
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *sig)(mem.addr + 0x91b500)
            for i, va in enumerate(HOOKS):
                hook(mem, va, lib.probe_hook(i))
            for i, slot in enumerate(SLOTS):
                struct.pack_into("<Q", mem.view, slot, lib.probe_hook(len(HOOKS) + i))
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, 0x01a1f100, C.addressof(guard))
            struct.pack_into("<Q", mem.view, 0x0273eb28, lib.pcg())
            struct.pack_into("<QI", mem.view, 0x02692228, lib.defs(), 0x100)
            struct.pack_into("<QI", mem.view, 0x026897f8, lib.objs(), 0x800)
            struct.pack_into("<i", mem.view, 0x02689818, 0)
            struct.pack_into("<4I", mem.view, 0x01ac62b0, 0x80000000, 0x80000000, 0x80000000, 0)
            struct.pack_into("<4f", mem.view, 0x01ac63c0, 0.5, 0.5, 0.5, 0.5)
            pm, pm_size = lib.probe_mem(), lib.probe_mem_size()
            probe = (C.c_uint8 * pm_size).from_address(pm)
            action = (C.c_float * 32).from_address(pm + 0x9000)
            rng = random.Random(5)
            out = (C.c_uint64 * 16384)()
            for case in range(CASES):
                g = bytearray(ABS_SIZE)
                for p in range(4):
                    base = PLAYERS - ABSTRACTION + p * 0x300
                    for o in range(0x2a2, 0x2aa, 2):  # sticks
                        struct.pack_into("<h", g, base + o, rng.choice((0, 300, -300, 20000, -32768, 32767, rng.randrange(-32768, 32768))))
                    for o in range(0x2ac, 0x300, 4):  # angles, motion, axes, ramp
                        struct.pack_into("<f", g, base + o, rng.choice((0.0, -0.0, rng.uniform(-1, 1), rng.uniform(-3.2, 3.2), 0.5)))
                    g[base + 0x2a0] = rng.choice((0, 0, 1))
                slot, player = rng.randrange(4), rng.choice((0, 0, 1, 2, 3, 4))
                state_p = PLAYERS + (player & 3) * 0x300
                per_frame = g[state_p - ABSTRACTION + 0x2a0] != 0 or g[PLAYERS - ABSTRACTION + (player & 3) * 0x300 + 0x2a0] != 0
                dt = rng.choice((0.0, 1 / 30, 1 / 144, rng.uniform(0, 0.05)))
                f2 = rng.choice((dt, 1 / 30, rng.uniform(0, 0.05)))
                seed = rng.getrandbits(64)
                acts = [rng.uniform(-1, 1) for _ in range(32)]
                results = []
                for side in (orig, lib.recon):
                    mem[ABSTRACTION:ABSTRACTION + ABS_SIZE] = bytes(g)
                    lib.probe_case(seed)
                    lib.probe_sway(0 if per_frame else 1)
                    for i in range(32):
                        action[i] = acts[i]
                    side(dt, f2, slot, player, mem.addr + state_p, lib.pcg() + 0x20 + slot * 0x1a0, pm + 0x9000)
                    n = lib.probe_log(out)
                    results.append((list(out[:n]), bytes(probe), bytes(mem[ABSTRACTION:ABSTRACTION + ABS_SIZE])))
                if results[0] != results[1]:
                    a, b = results
                    first = next((i for i in range(min(len(a[0]), len(b[0]))) if a[0][i] != b[0][i]), None)
                    pdiff = [hex(i) for i in range(pm_size) if a[1][i] != b[1][i]][:6]
                    adiff = [hex(ABSTRACTION + i) for i in range(ABS_SIZE) if a[2][i] != b[2][i]][:6]
                    ctx = lambda L: [hex(x) for x in L[max(0, (first or 0) - 6):(first or 0) + 6]]
                    raise AssertionError((case, "slot", slot, "player", player, "per_frame", per_frame, "log",
                                          len(a[0]), len(b[0]), first, ctx(a[0]), ctx(b[0]), "probe", pdiff, "state", adiff))
            print(f"player_control_update_player: {CASES} cases identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
