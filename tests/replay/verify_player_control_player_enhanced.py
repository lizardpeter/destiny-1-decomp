"""The enhanced player_control_update_player (P0020, enhanced/.../player_control_player.cpp) against the original
(native replay, replay.py), with the faithful test's callee recorders and cases.

- Stick look (the look player's per-frame mode off: the controller): every call, every byte of the probe memory,
  the abstraction state and the action must be what the original leaves, aim friction included.
- Per-frame look (the keyboard and mouse): the same, against the original with its aim friction made neutral
  (the tuning block's two friction scales 0), so the only difference allowed is the friction the mouse doesn't
  get, and that its turn is the original's for a unit that stands still while this one's turn speeds are slowed by its
  movement (P0233). With mouse_zoom_scale other than 1 and a zoom level, the look action is the original's with its zoom
  slowdown (clamped to 0.02-1) raised to mouse_zoom_scale, to float rounding (those cases run without moving
  platforms, whose turn is added to the look).
"""
import ctypes as C
import math
import random
import struct
import sys

import replay
import verify_player_control_player as faithful

FUNCTIONS = []  # P0020: tested here, recorded in records/patches.tsv
CASES = 3000
ACTION = 0x9000


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("player_control_player_enhanced_probe.cpp", tmp,
                           ["evil/shared/engine/source/omaha/player_control/player_control_player.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/player_control/player_control_player.cpp",
                            "../enhanced/evil/shared/engine/source/omaha/player_control/view_facing.cpp"])
        for name in ("probe_hook", "probe_mem", "probe_mem_size", "pcg", "defs", "objs"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_case.argtypes = [C.c_uint64]
        lib.probe_exponent.argtypes = [C.c_float]
        lib.probe_ads.argtypes = [C.c_float]
        lib.probe_shown.argtypes = [C.c_float] * 3
        lib.probe_slowing.argtypes = [C.c_float]
        lib.probe_zoom_values.argtypes = [C.c_void_p]
        sig = [C.c_float, C.c_float, C.c_int32, C.c_uint32, C.c_void_p, C.c_void_p, C.c_void_p]
        lib.recon_enhanced.argtypes = sig
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *sig)(mem.addr + 0x91b500)
            for i, va in enumerate(faithful.HOOKS):
                faithful.hook(mem, va, lib.probe_hook(i))
            for i, slot in enumerate(faithful.SLOTS):
                struct.pack_into("<Q", mem.view, slot, lib.probe_hook(len(faithful.HOOKS) + i))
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
            action = (C.c_float * 32).from_address(pm + ACTION)
            zoomv = (C.c_float * 3)()
            rng = random.Random(6)
            out = (C.c_uint64 * 16384)()
            A, AS = faithful.ABSTRACTION, faithful.ABS_SIZE
            counts = {"stick": 0, "per-frame": 0, "zoom exponent": 0}
            for case in range(CASES):
                g = bytearray(AS)
                for p in range(4):
                    base = faithful.PLAYERS - A + p * 0x300
                    for o in range(0x2a2, 0x2aa, 2):
                        struct.pack_into("<h", g, base + o, rng.choice((0, 300, -300, 20000, -32768, 32767, rng.randrange(-32768, 32768))))
                    for o in range(0x2ac, 0x300, 4):
                        struct.pack_into("<f", g, base + o, rng.choice((0.0, -0.0, rng.uniform(-1, 1), rng.uniform(-3.2, 3.2), 0.5)))
                    g[base + 0x2a0] = rng.choice((0, 1))
                slot, player = rng.randrange(4), rng.choice((0, 0, 1, 2, 3, 4))
                state_p = faithful.PLAYERS + (player & 3) * 0x300
                look_per_frame = g[state_p - A + 0x2a0] != 0  # 00928560(player) is the same player here
                dt = rng.choice((1 / 30, 1 / 144, rng.uniform(0.0002, 0.05)))
                f2 = rng.choice((dt, rng.uniform(0, 0.05)))
                exponent = rng.choice((1.0, 1.0, 1.5, 0.5)) if look_per_frame else rng.choice((1.0, 1.5))
                ads = rng.choice((1.0, 0.75, 2.0)) if exponent != 1.0 else 1.0
                seed = rng.getrandbits(64)
                slowing = rng.choice((1.0, 0.4, 0.75))
                acts = [rng.uniform(-1, 1) for _ in range(32)]
                results = []
                for side in (orig, lib.recon_enhanced):
                    mem[A:A + AS] = bytes(g)
                    lib.probe_case(seed)
                    lib.probe_sway(0 if look_per_frame else 1)
                    lib.probe_exponent(exponent)
                    lib.probe_ads(ads)
                    # the unit moves: the turn speeds are slowed. Not the mouse's (P0233): it turns as the original standing still
                    lib.probe_slowing(1.0 if side is orig and look_per_frame else slowing)
                    lib.probe_platforms(0 if exponent != 1.0 else 1)  # a platform's turn would add to the scaled look
                    if side is orig and look_per_frame:
                        lib.probe_no_friction()
                    for i in range(32):
                        action[i] = acts[i]
                    side(dt, f2, slot, player, mem.addr + state_p, lib.pcg() + 0x20 + slot * 0x1a0, pm + ACTION)
                    n = lib.probe_log(out)
                    mem_bytes = bytes(probe)
                    results.append((list(out[:n]), mem_bytes[:ACTION] + mem_bytes[ACTION + 128:], list(action),
                                    bytes(mem[A:A + AS])))
                (lo, mo, ao, so), (le, me, ae, se) = results
                where = (case, "slot", slot, "player", player, "per_frame", look_per_frame, "exponent", exponent)
                if lo != le and look_per_frame and len(lo) == len(le):
                    # The platform turn (000ab3c0) is given the look action: the zoom exponent changes it, and with
                    # the original's friction neutralised (rate + 0 x friction) a zero look can come out +0 there.
                    ks = [i for i in range(len(lo)) if lo[i] != le[i]]
                    zero = lambda i: {lo[i], le[i]} == {0, 0x80000000}
                    if all(i >= 2 and (lo[i - 1] == 0x2c or lo[i - 2] == 0x2c) and (exponent != 1.0 or zero(i)) for i in ks):
                        le = lo
                if lo != le:
                    k = next((i for i in range(min(len(lo), len(le))) if lo[i] != le[i]), min(len(lo), len(le)))
                    raise AssertionError(where + ("calls", len(lo), len(le), k, [hex(x) for x in lo[max(0, k - 8):k + 6]],
                                                  [hex(x) for x in le[max(0, k - 8):k + 6]]))
                assert so == se, where + ("state",)
                if not look_per_frame:
                    counts["stick"] += 1
                    assert mo == me and struct.pack("<32f", *ao) == struct.pack("<32f", *ae), where + ("stick look must be the original",
                                                          [hex(i) for i in range(len(mo)) if mo[i] != me[i]][:6],
                                                          [(i, ao[i], ae[i]) for i in range(32) if ao[i] != ae[i]])
                    continue
                counts["per-frame"] += 1
                # the original's friction scales are 0 here; the enhanced side's tuning block is untouched
                pc = lib.pcg() - pm + 0x20 + slot * 0x1a0
                # the recoil bookkeeping (control +0xd0-+0xdc) takes the look action's pitch, which the zoom exponent changes
                kick = range(pc + 0xd0, pc + 0xe0) if exponent != 1.0 else range(0)
                diff = [i for i in range(len(mo)) if mo[i] != me[i] and not (0x800 + 0x1c0 <= i < 0x800 + 0x1c8) and i not in kick]
                assert not diff, where + ("probe memory", [hex(i) for i in diff[:6]])
                unit, = struct.unpack_from("<i", mo, pc)
                zoom, = struct.unpack_from("<h", mo, pc + 0x4e)
                lib.probe_zoom_values(zoomv)
                y, p, mag = zoomv
                scaled = exponent != 1.0 and player <= 3 and unit != -1 and zoom != -1 and mag > 0.01
                for i in range(32):
                    if i in (5, 6) and scaled:
                        s = (y if i == 5 else p) / mag
                        if s == 0.0:  # the original's look is 0 here: no ratio to check
                            continue
                        f = min(max(s, 0.02), 1.0) ** exponent * ads / s
                        assert math.isclose(ae[i], ao[i] * f, rel_tol=2e-5, abs_tol=1e-12), where + ("look", i, ao[i], ae[i], f)
                    else:
                        assert ae[i] == ao[i] or (math.isnan(ae[i]) and math.isnan(ao[i])), where + ("action", i, ao[i], ae[i])
                counts["zoom exponent"] += scaled
            # P0238: a mouse's turn in frames of no length is the next frame's, all of it, and nothing of it is left after that
            short = scaled = 0
            lib.probe_own_rates(1)
            for case in range(400):
                seed, slot, state_p = rng.getrandbits(64), rng.randrange(4), faithful.PLAYERS
                turns = [(rng.uniform(-0.1, 0.1), rng.uniform(-0.05, 0.05)) for _ in range(rng.randrange(2, 5))]
                def frame(dt, turn):
                    mem[A:A + AS] = bytes(AS)
                    mem[state_p + 0x2a0] = 1
                    struct.pack_into("<f", mem.view, state_p + 0x2c8, turn[0])
                    struct.pack_into("<f", mem.view, state_p + 0x2d0, turn[1])
                    lib.probe_case(seed)
                    lib.probe_sway(0), lib.probe_exponent(1.0), lib.probe_ads(1.0), lib.probe_slowing(1.0), lib.probe_platforms(0)
                    lib.recon_enhanced(dt, 0.0, slot, 0, mem.addr + state_p, lib.pcg() + 0x20 + slot * 0x1a0, pm + ACTION)
                    left = struct.unpack_from("<f", mem.view, state_p + 0x2c8)[0], struct.unpack_from("<f", mem.view, state_p + 0x2d0)[0]
                    assert left == struct.unpack("<2f", struct.pack("<2f", *turn)), (case, "the axes", left, turn)
                    return action[5], action[6]
                still = frame(1 / 60, (0.0, 0.0))
                whole = frame(1 / 60, (sum(t[0] for t in turns), sum(t[1] for t in turns)))
                if not all(math.isfinite(x) for x in still + whole):  # (random turn speeds)
                    continue
                for t in turns[:-1]:
                    frame(rng.choice((0.0, 1e-6, 1e-4)), t)
                kept = frame(1 / 60, turns[-1])
                after = frame(1 / 60, (0.0, 0.0))
                assert all(math.isclose(k, w, rel_tol=1e-4, abs_tol=1e-6) for k, w in zip(kept, whole)), (case, "kept", kept, whole)
                assert after == still, (case, "left over", after, still)
                short += whole != still
                # motion the last camera showed at another scale keeps that one
                lib.probe_shown(turns[0][0], turns[0][1], 3.0)
                shown, lib_still = frame(1 / 60, (0.0, 0.0)), still
                lib.probe_shown(0.0, 0.0, 1.0)
                if whole != still:
                    own = [(w - s) / (sum(t[i] for t in turns) * v) for i, (w, s, v) in enumerate(zip(whole, still, (2.0943952, 1.0471976)))]
                    want = [s + turns[0][i] * (3.0 - own[i]) for i, s in enumerate(lib_still)]
                    assert all(math.isclose(x, w, rel_tol=1e-3, abs_tol=1e-5) for x, w in zip(shown, want)), (case, "shown", shown, want)
                    scaled += 1
            assert short > 50, short
            print(f"a mouse's turn in frames of no length: {short} came with the next frame", flush=True)
            print(f"enhanced player_control_update_player: {CASES} cases ({counts['stick']} stick look identical to the "
                  f"original; {counts['per-frame']} per-frame look identical but for the aim friction, "
                  f"{counts['zoom exponent']} of them with the zoom exponent)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
