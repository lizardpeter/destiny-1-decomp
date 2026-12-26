"""Input settings, map transitions, button queries and stick curves against the executable.

The replay image does not apply relocations. The settings pointer alternates between the direct
globals and a second independent block so an accidental direct reference is visible. The curve
and preference providers are stand-ins. Trace every call with both blocks and all scratch state.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [
    ("ps4-0133", "00925ee0", "input_abstraction_initialize"),
    ("ps4-0133", "009261d0", "input_abstraction_dispose"),
    ("ps4-0133", "009261f0", "input_abstraction_initialize_for_new_map"),
    ("ps4-0133", "009262f0", "input_abstraction_dispose_from_old_map"),
    ("ps4-0133", "00926320", "input_abstraction_sticks_to_float"),
    ("ps4-0133", "00926600", "input_abstraction_reset_player"),
    ("ps4-0133", "00928520", "input_abstraction_copy_preferences"),
    ("ps4-0133", "00928560", "input_abstraction_player_state"),
    ("ps4-0133", "00928590", "input_abstraction_turn_speed"),
    ("ps4-0133", "00928610", "input_abstraction_button_frames"),
    ("ps4-0133", "00928670", "input_abstraction_look_rate"),
]
G, SIZE, RELOC = 0x0273ed40, 0xeb0, 0x01a1f5b8
CASES = 2048
# The independent arena includes padding on either side of every output. The table is large
# enough to observe the entire signed eight-bit speed index without accessing unowned memory.
PROFILE, TABLE, CFG, STICKS, SPEED, OUT = 0xf00, 0x1400, 0x1b00, 0x1c00, 0x1c20, 0x1d00


def main(eboot):
    with replay.tempdir() as tmp, replay.map_image(eboot) as mem:
        lib = replay.build("input_preferences_probe.cpp", tmp,
                           ["evil/shared/engine/source/engine/input/input_preferences.cpp"])
        ptr, i32, u32 = C.c_void_p, C.c_int32, C.c_uint32
        signatures = [
            (lib.recon_init, None), (lib.recon_dispose, None), (lib.recon_new_map, None), (lib.recon_old_map, None),
            (lib.recon_sticks, None, i32, ptr, ptr), (lib.recon_reset, None, u32), (lib.recon_copy, ptr, ptr, i32),
            (lib.recon_state, ptr, i32), (lib.recon_speed, None, i32, ptr), (lib.recon_frames, C.c_uint8, i32, u32),
            (lib.recon_look, None, ptr, ptr, C.c_uint8, ptr, C.c_float),
        ]
        calls = []
        for (_, va, name), (fn, result, *args) in zip(FUNCTIONS, signatures, strict=True):
            fn.argtypes, fn.restype = args, result
            calls.append((name, mem.function(int(va, 16), result, *args), fn))

        arena = C.create_string_buffer(0x1e00)
        base = C.addressof(arena)
        trace, hooks = [], []

        def snapshot():
            return bytes(mem[G:G + SIZE]), arena.raw

        def hook(va, fn, result=None, *types):
            def record(*args):
                trace.append((va, args, snapshot()))
                return fn(*args)
            callback = C.CFUNCTYPE(result, *types)(record)
            hooks.append(callback)
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(callback, ptr).value) + b"\xff\xe0"

        # memcpy and memset are compared by their effects, not by their call counts.
        for va, fn in ((0x012aa7c0, C.CDLL(None).memcpy), (0x012aa980, C.CDLL(None).memset)):
            mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", C.cast(fn, ptr).value) + b"\xff\xe0"
        hook(0xad120, lambda: 0, u32)
        hook(0xad140, lambda: 0, C.c_uint64)
        hook(0xad470, lambda p: connected[p], C.c_uint8, i32)
        hook(0x697a0, lambda: time_ms, u32)
        hook(0x9496e0, lambda p: profile, ptr, u32)
        hook(0x526f80, lambda: table, ptr)
        hook(0x5287f0, lambda p: cfg, ptr, i32)
        hook(0x239650, lambda curve, magnitude: response, C.c_float, ptr, C.c_float)

        rng = random.Random(0x926320)
        for case in range(CASES):
            g = bytearray(rng.randbytes(SIZE))
            scratch = bytearray(rng.randbytes(len(arena)))
            indirect = base if case & 1 else mem.addr + G
            struct.pack_into("<Q", mem.view, RELOC, indirect)
            p, button = (case >> 1) & 3, case % 21
            player = 0x2a0 + 0x300 * p
            state = scratch if case & 1 else g
            key = player + 20 * button
            state[key + 4] = rng.randrange(256)
            binding = rng.randrange(36)
            struct.pack_into("<ii", state, key + 12, binding, rng.choice((0x25, binding, binding + 1)))
            g[0xea9] = rng.choice((0, 1, 1, 255))
            g[player + 0x2a0] = rng.choice((0, 1, 255))
            struct.pack_into("<8f", g, player + 0x2c0, *(rng.uniform(-3, 3) for _ in range(8)))
            struct.pack_into("<2f", g, p * 0xa8, rng.uniform(-8, 8), rng.uniform(-8, 8))
            struct.pack_into("<2f", scratch, CFG + 0x30, rng.uniform(-3, 3), rng.uniform(-3, 3))
            struct.pack_into("<2f", scratch, SPEED, rng.uniform(-4, 4), rng.uniform(-4, 4))
            rel = rng.choice((0, 0x40, -0x80, -base - CFG - 0x10))
            struct.pack_into("<q", scratch, CFG + 0x10, rel)
            axes = [rng.choice((-32768, -32767, -1, 0, 1, 3, 4, 32767, rng.randrange(-32768, 32768))) for _ in range(4)]
            struct.pack_into("<4h", scratch, STICKS, *axes)
            response = rng.choice((float("nan"), -1.0, -0.0, 0.0, 0.5, 1.0, 1.5, rng.random()))
            connected = [rng.choice((0, 1, 255)) for _ in range(4)]
            time_ms = rng.getrandbits(32)
            profile = rng.choice((None, base + PROFILE, base + PROFILE))
            table = rng.choice((None, base + TABLE, base + TABLE))
            cfg = rng.choice((None, base + CFG, base + CFG, base + CFG))
            dt = rng.choice((-1, 0, 0.0001, 0.00010001, 1 / 60, float("nan"), rng.random()))
            out = base + OUT
            look = (mem.addr + G + player, base + SPEED, rng.choice((0, 1, 128)),
                    rng.choice((out, base + SPEED, base + SPEED + 4)), dt)
            inputs = [(), (), (), (), (p, base + STICKS, out), (rng.choice((p, p, p, 4, 0xffffffff)),),
                      (out, p), (p,), (p, out), (p, button), look]
            for (name, original, recon), args in zip(calls, inputs, strict=True):
                results = []
                for fn in (original, recon):
                    mem[G:G + SIZE] = g
                    arena.raw = bytes(scratch)
                    trace.clear()
                    results.append((fn(*args), snapshot(), trace.copy()))
                if results[0] != results[1]:
                    diffs = [[hex(i) for i, (a, b) in enumerate(zip(left, right)) if a != b][:8]
                             for left, right in zip(results[0][1], results[1][1])]
                    raise AssertionError((name, case, diffs, [r[0] for r in results],
                                          [[event[:2] for event in r[2]] for r in results]))
        print(f"input_preferences: {len(calls)} functions, {CASES} cases each identical", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
