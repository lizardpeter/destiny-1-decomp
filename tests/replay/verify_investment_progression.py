"""spasaha/investment/investment_progression.cpp against the original (native replay, replay.py).

progression_find_record (00275a00): the definitions manager, the context's profile and the equipped-item iterator
are hooked to probe stand-ins, and the context, account, character and items are probe objects. Each case
randomises the definitions' scopes (0-2 and others) and account slots, the character's record list (count 0,
negative or up to 127), the items' progression indices and ids (repeats, missing items) and the number of
equipped entries, and asks for a random index (-1, near the defined ones, any i16). Both sides must make the
same calls, return the same record and leave the probe memory identical.

progression_walk_steps (00274af0) calls nothing and reads only its definition. Each case builds a step table in
probe memory (random counts including 0, negative and counts whose low 32 bits are not positive; costs including
0 and negative ones; the repeat-last flag) or passes no definition, picks a total (boundaries of the cumulative
costs, extremes, random), and a random subset of the four outputs. Both sides must write the same outputs and
leave the rest of the buffer alone. The level table (definitions index 117, docs/investment.md) is walked at
every threshold and one point either side. Repeating tables whose last step costs 0 or less are not run:
neither side would return (B0200); their last step costs at least 1000 so a lap count stays bounded.
"""
import ctypes as C
import random
import struct
import sys

import replay

FUNCTIONS = [("ps4-0133", "00274af0", "progression_walk_steps"),
             ("ps4-0133", "00275a00", "progression_find_record"),
             ("ps4-0133", "00275370", "progression_apply_to_record"),
             ("ps4-0133", "00274fd0", "progression_policy_applies"),
             ("ps4-0133", "00274c10", "progression_rank_cap"),
             ("ps4-0133", "00275220", "progression_policy_terms"),
             ("ps4-0133", "00275200", "policy_combine_or"),
             ("ps4-0133", "00275210", "policy_combine_and"),
             ("ps4-0133", "00274230", "progression_grant_category"),
             ("ps4-0133", "002741c0", "progression_grant_list"),
             ("ps4-0133", "00274e30", "progression_record_rank")]
# Probe stand-ins by hook number (probe_hook): installed per test, in order, as each needs them.
HOOKS = {0: 0x25a550, 1: 0x2601f0, 2: 0x2693a0, 3: 0x269300, 4: 0x274c10, 5: 0x275220, 6: 0x26a4a0,
         7: 0x28eba0, 8: 0x28e530, 9: 0x1016840, 10: 0x260190, 11: 0x269780, 12: 0x275370, 13: 0x28d4f0}
# Image vtable slots the probe's stand-ins fill (replay.py maps the image without relocations).
VTABLE_SLOTS = {9: 0x190f7d0 + 0x10, 14: 0x190fc30 + 0x08, 15: 0x190fc30 + 0x10}
COMBINE_TABLE = 0x0190fba0  # {?, fn} rows: or (00275200), and (00275210); replay.py does not relocate
STACK_GUARD = 0x01a1f100
CASES = 20000
LEVEL_STEPS = [0, 900, 4100, 5000, 6000, 7000, 8000] + [9000] * 30 + [10000, 15000, 20000]
SIG = [C.c_void_p, C.c_int32, C.c_void_p, C.c_void_p, C.c_void_p, C.c_void_p]


def table(buf, repeat, count, costs):
    """Lay out a ProgressionDefinition at buf+0: header, then the array header at +0x30, steps from +0x40."""
    C.memset(buf, 0xA5, 0x1000)
    struct.pack_into("<5sB2sqq", (C.c_char * 0x18).from_address(buf), 0, b"\x11" * 5, repeat, b"\x22\x22", count, 0x20)
    for i, c in enumerate(costs):
        struct.pack_into("<ihh", (C.c_char * 8).from_address(buf + 0x40 + 8 * i), 0, c, 0x3333, 0x4444)


def run(fn, defn, total, outs, mask):
    for i in range(4):
        outs[i] = 0x5A5A5A5A
    ptrs = [C.addressof(outs) + 4 * i if mask >> i & 1 else None for i in range(4)]
    fn(defn, total, *ptrs)
    return list(outs)


def main(eboot):
    with replay.tempdir() as tmp:
        lib = replay.build("investment_progression_probe.cpp", tmp, ["evil/shared/engine/source/spasaha/investment/investment_progression.cpp"])
        lib.probe_walk_steps.restype = C.c_uint64
        recon = C.CFUNCTYPE(None, *SIG)(lib.probe_walk_steps())
        buf = C.create_string_buffer(0x1000)
        base = C.addressof(buf)
        outs = (C.c_int32 * 4)()
        with replay.map_image(eboot) as mem:
            orig = C.CFUNCTYPE(None, *SIG)(mem.addr + 0x274af0)
            rng = random.Random(117)

            def compare(case, defn, total, mask):
                snap = bytes(buf)
                a = run(orig, defn, total, outs, mask)
                after = bytes(buf)
                C.memmove(base, snap, 0x1000)
                b = run(recon, defn, total, outs, mask)
                if a != b or after != bytes(buf):
                    raise AssertionError((case, "total", total, "mask", mask, "orig", a, "recon", b))
                return a

            # The level table: every threshold and its neighbours.
            table(base, 0, len(LEVEL_STEPS), LEVEL_STEPS)
            cumulative, levels = 0, []
            for c in LEVEL_STEPS:
                cumulative += c
                for t in (cumulative - 1, cumulative, cumulative + 1):
                    levels.append(compare("level", base, t, 0xF)[0])
            if max(levels) != 40:
                raise AssertionError(("level table tops out at", max(levels)))
            for case in range(CASES):
                repeat = rng.random() < 0.4
                n = rng.choice([0, 1, 2, 3, 5, 8, 40, rng.randrange(1, 60)])
                costs = [rng.choice([0, -1, 1, 7, 900, rng.randrange(-50, 5000), rng.randrange(1, 1 << 20)]) for _ in range(n)]
                count = rng.choice([n] * 8 + [-1, -n, (1 << 32), (1 << 32) + n, 0x80000000 + n])
                if repeat and count > 0 and 0 < (count & 0xFFFFFFFF) < (1 << 31):
                    count = n  # the repeated step is a real one,
                    if n and costs[-1] < 1000:  # costs enough to end (B0200) in a bounded number of laps
                        costs[-1] = rng.randrange(1000, 1 << 20)
                table(base, 1 if repeat else 0, count, costs)
                sums = [sum(costs[:k]) for k in range(n + 1)]
                total = rng.choice([0, -1, 1, 0x7FFFFFFF, -0x80000000, rng.randrange(-1000, 1 << 21),
                                    rng.choice(sums) + rng.choice([-1, 0, 1])])
                total = (total + (1 << 31)) % (1 << 32) - (1 << 31)
                defn = None if rng.random() < 0.03 else base
                compare(case, defn, total, rng.randrange(16))
            print(f"progression_walk_steps: level table and {CASES} cases identical", flush=True)
            find_record(lib, mem)
            policies(lib, mem)
            apply_to_record(lib, mem)
            grant_category(lib, mem)
            grant_list(lib, mem)
            record_rank(lib, mem)


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def find_record(lib, mem):
    """progression_find_record (00275a00): every callee is a probe stand-in (definitions, context, iterator)."""
    for name in ("probe_find_record", "probe_mem", "probe_mem_size", "probe_context", "probe_hook"):
        getattr(lib, name).restype = C.c_uint64
    lib.probe_case.argtypes = [C.c_uint64]
    lib.probe_log.restype = C.c_uint32
    sig = [C.c_void_p, C.c_uint32]
    orig = C.CFUNCTYPE(C.c_uint64, *sig)(mem.addr + 0x275a00)
    recon = C.CFUNCTYPE(C.c_uint64, *sig)(lib.probe_find_record())
    for i in (0, 1, 2, 3):
        hook(mem, HOOKS[i], lib.probe_hook(i))
    guard = C.c_uint64(0x5151)
    struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))
    pm, size, ctx = lib.probe_mem(), lib.probe_mem_size(), lib.probe_context()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(275)
    found = {0: 0, 1: 0, 2: 0, None: 0}
    for case in range(CASES):
        seed = rng.getrandbits(64)
        index = rng.choice([-1, rng.randrange(-3, 67), rng.randrange(-0x8000, 0x8000)]) & 0xFFFF
        index |= rng.choice([0, 0, 0, rng.getrandbits(16)]) << 16  # whatever the caller left above the i16
        results = []
        for side in (orig, recon):
            lib.probe_case(seed)
            r = side(ctx, index)
            n = lib.probe_log(log)
            results.append((r - pm if r else None, list(log[:n]), bytes(probe)))
        if results[0] != results[1]:
            (ra, la, ma), (rb, lb, mb) = results
            raise AssertionError((case, "index", index, "result", ra, rb, "log", la[:24], lb[:24],
                                  "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6]))
        r = results[0][0]
        found[None if r is None else 0 if r < 0x4000 else 1 if r < 0x8000 else 2] += 1
    print(f"progression_find_record: {CASES} cases identical (account {found[0]}, character {found[1]}, "
          f"item {found[2]}, none {found[None]})", flush=True)


def policies(lib, mem):
    """The policy helpers (00274fd0, 00274c10, 00275220) and the combine operators. The operators run on every
    pair of bytes. The helpers call each other at their original addresses (the original ones, on both sides);
    the unlock expression calls are probe stand-ins and the combine table gets its relocated pointers."""
    lib.probe_combine.restype = C.c_uint64
    for va in (0x275200, 0x275210):
        orig = C.CFUNCTYPE(C.c_uint8, C.c_uint8, C.c_uint8)(mem.addr + va)
        recon = C.CFUNCTYPE(C.c_uint8, C.c_uint8, C.c_uint8)(lib.probe_combine(va == 0x275210))
        for a in range(256):
            for b in range(256):
                if orig(a, b) != recon(a, b):
                    raise AssertionError((hex(va), a, b, orig(a, b), recon(a, b)))
    print("policy_combine_or, policy_combine_and: every pair of bytes identical", flush=True)
    for row, va in enumerate((0x275200, 0x275210)):
        struct.pack_into("<Q", mem.view, COMBINE_TABLE + 16 * row + 8, mem.addr + va)
    for i in (7, 8):
        hook(mem, HOOKS[i], lib.probe_hook(i))
    lib.probe_policy_run.restype = C.c_uint64
    lib.probe_policy_run.argtypes = [C.c_uint64, C.c_uint64, C.c_int]
    for name in ("probe_policy_applies", "probe_rank_cap", "probe_policy_terms"):
        getattr(lib, name).restype = C.c_uint64
    pm, size = lib.probe_mem(), lib.probe_mem_size()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(4)
    for kind, va, name in ((0, 0x274fd0, "progression_policy_applies"), (1, 0x274c10, "progression_rank_cap"),
                           (2, 0x275220, "progression_policy_terms")):
        recon = getattr(lib, "probe_" + name.split("_", 1)[1])()
        values = set()
        for case in range(CASES):
            seed = rng.getrandbits(64)
            results = []
            for fn in (mem.addr + va, recon):
                r = lib.probe_policy_run(fn, seed, kind)
                n = lib.probe_log(log)
                results.append((r, list(log[:n]), bytes(probe)))
            if results[0] != results[1]:
                (ra, la, ma), (rb, lb, mb) = results
                raise AssertionError((name, case, hex(seed), "result", ra, rb, "log", la[:40], lb[:40],
                                      "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6]))
            values.add(results[0][0] if kind < 2 else bytes(probe[0x180a0:0x180ac]))
        print(f"{name}: {CASES} cases identical ({len(values)} distinct results)", flush=True)


def apply_to_record(lib, mem):
    """progression_apply_to_record (00275370): the probe builds each case (step table, record, target, the policy
    terms its hooked helpers return, amount) and runs one side on it; results, calls and memory must agree."""
    for i in (4, 5, 6):
        hook(mem, HOOKS[i], lib.probe_hook(i))
    lib.probe_apply.restype = C.c_uint64
    lib.probe_apply_run.restype = C.c_int32
    lib.probe_apply_run.argtypes = [C.c_uint64, C.c_uint64]
    pm, size = lib.probe_mem(), lib.probe_mem_size()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(370)
    lib.probe_reached.restype = C.c_uint32
    lib.probe_state_calls.restype = C.c_uint32
    crossed = early = 0
    for case in range(CASES):
        seed = rng.getrandbits(64)
        results = []
        for fn in (mem.addr + 0x275370, lib.probe_apply()):
            r = lib.probe_apply_run(fn, seed)
            n = lib.probe_log(log)
            results.append((r, list(log[:n]), bytes(probe)))
        if results[0] != results[1]:
            (ra, la, ma), (rb, lb, mb) = results
            raise AssertionError((case, hex(seed), "result", ra, rb, "log", la[:40], lb[:40],
                                  "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6]))
        crossed += lib.probe_reached() > 0
        early += lib.probe_state_calls() == 0  # returned at the negligible-multiplier check
    print(f"progression_apply_to_record: {CASES} cases identical ({crossed} crossed a rank, {early} returned "
          f"at the multiplier check)", flush=True)


def grant_category(lib, mem):
    """progression_grant_category (00274230): every callee is a stand-in, progression_apply_to_record included
    (it uses part of the amount, sometimes more or the wrong sign, so the caller's loops are exercised)."""
    for i in (9, 10, 11, 12, 13):
        hook(mem, HOOKS[i], lib.probe_hook(i))
    for i, va in VTABLE_SLOTS.items():
        struct.pack_into("<Q", mem.view, va, lib.probe_hook(i))
    lib.probe_grant_run.restype = C.c_uint64
    lib.probe_grant_run.argtypes = [C.c_uint64, C.c_uint64]
    lib.probe_grant.restype = C.c_uint64
    pm, size = lib.probe_mem(), lib.probe_mem_size()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(4230)
    applied = 0
    for case in range(CASES):
        seed = rng.getrandbits(64)
        results = []
        for fn in (mem.addr + 0x274230, lib.probe_grant()):
            r = lib.probe_grant_run(fn, seed)
            n = lib.probe_log(log)
            results.append((r, list(log[:n]), bytes(probe)))
        if results[0] != results[1]:
            (ra, la, ma), (rb, lb, mb) = results
            raise AssertionError((case, hex(seed), "apply calls", ra, rb, "log", la[:60], lb[:60],
                                  "memory", [hex(i) for i in range(size) if ma[i] != mb[i]][:6]))
        applied += results[0][0] > 0
    print(f"progression_grant_category: {CASES} cases identical ({applied} applied to records)", flush=True)


def grant_list(lib, mem):
    """progression_grant_list (002741c0), with progression_grant_category stood in for (logged)."""
    hook(mem, 0x274230, lib.probe_hook(16))
    lib.probe_grant_list_run.argtypes = [C.c_uint64, C.c_uint64]
    lib.probe_grant_list.restype = C.c_uint64
    pm, size = lib.probe_mem(), lib.probe_mem_size()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(0x41c0)
    calls = 0
    for case in range(CASES):
        seed = rng.getrandbits(64)
        results = []
        for fn in (mem.addr + 0x2741c0, lib.probe_grant_list()):
            lib.probe_grant_list_run(fn, seed)
            n = lib.probe_log(log)
            results.append((list(log[:n]), bytes(probe)))
        if results[0] != results[1]:
            raise AssertionError((case, hex(seed), results[0][0][:30], results[1][0][:30]))
        calls += len(results[0][0]) // 6
    print(f"progression_grant_list: {CASES} cases identical ({calls} grants passed on)", flush=True)


def record_rank(lib, mem):
    """progression_record_rank (00274e30): the definitions manager and slot +0x478 stood in for (logged)."""
    hook(mem, HOOKS[0], lib.probe_hook(0))
    lib.probe_record_rank_run.argtypes = [C.c_uint64, C.c_uint64]
    lib.probe_record_rank_run.restype = C.c_int32
    lib.probe_record_rank.restype = C.c_uint64
    pm, size = lib.probe_mem(), lib.probe_mem_size()
    probe = (C.c_uint8 * size).from_address(pm)
    log = (C.c_uint64 * 4096)()
    rng = random.Random(0x4e30)
    ranks = set()
    for case in range(CASES):
        seed = rng.getrandbits(64)
        results = []
        for fn in (mem.addr + 0x274e30, lib.probe_record_rank()):
            r = lib.probe_record_rank_run(fn, seed)
            n = lib.probe_log(log)
            results.append((r, list(log[:n]), bytes(probe)))
        if results[0] != results[1]:
            raise AssertionError((case, hex(seed), results[0][:2], results[1][:2]))
        ranks.add(results[0][0])
    print(f"progression_record_rank: {CASES} cases identical ({len(ranks)} distinct ranks)", flush=True)


if __name__ == "__main__":
    main(sys.argv[1])
