"""The backend's progression code (backend/src/progression.rs) against the original client.

The original chain runs from progression_grant_category (00274230) down: apply to record (00275370), rank cap
(00274c10), policy terms (00275220) and policies (00274fd0), the step walk (00274af0), the unlock expressions
(0028eba0, 0028e530, 0028e590, 0028cfe0, 0028d160), the definitions manager's own row functions (0025b470,
0025b3f0, 0025b430) and the character record iterator (00273d50, 00273e80). It reads the real definitions: the
progression table and the grant categories extracted from the game's packages (analysis/ps4-0133/investment/).
Only the leaves are stood in for (backend_progression_probe.cpp): the context's objects, the inventory iterator,
and the two outside effects, rank reached (0026a4a0) and unlock counter add (0028d4f0), which are logged.

Each case is a grant of a random category (all 204, those with several progressions, policies or counter
effects weighted up) and amount (typical XP, small, negative, extreme) to an account, a character's record list
and an inventory whose records carry the category's progressions and others, with random totals and
accumulators, snapshot items and rank budgets, under random unlock states. The same cases go to the Rust
(`cargo test replay_cases`, D1_PROGRESSION_REPLAY), which must give the same records, the same events in the
same order, and trap where the original traps (B0203). The shipped expressions exercise little of the unlock
evaluator, so 20,000 random programs (verify_unlock.py's) also go through the original unlock_expression_value
(0028e590) and the Rust evaluator, which must agree, traps included.
"""
import ctypes as C
import json
import pathlib
import random
import struct
import subprocess
import sys

import replay
import verify_unlock

# Checks the backend against the original, not a reconstruction in src/: it covers no function's record.
FUNCTIONS = []
ROOT = pathlib.Path(__file__).resolve().parents[2]
TAGS = ROOT / "analysis/ps4-0133/investment/tags"
PROGRESSIONS = TAGS / "80a5ffc4.bin"  # investment root +0x338
CATEGORIES = TAGS / "80a5ffc6.bin"    # investment root +0x358
HOOKS = {0: 0x25a550, 1: 0x2601f0, 2: 0x1016840, 3: 0x260190, 4: 0x269780, 5: 0x26a4a0, 6: 0x28d4f0}
INVENTORY_VTABLE_NEXT = 0x190f7d0 + 0x10
RECORD_ITERATOR = {0x190fc30 + 0x08: 0x273d50, 0x190fc30 + 0x10: 0x273e80}
COMBINE_TABLE = 0x0190fba0  # rows {?, fn}: or (00275200), and (00275210)
STACK_GUARD = 0x01a1f100
CASES = 6000
EXPRESSIONS = 20000
STATES = 24
LOGGED = 2730

ACCOUNT, CHARACTER, PROFILE, ITEMS, SNAPSHOT, EQUIPPED = 0x0, 0x4000, 0x8000, 0xd000, 0x10000, 0x11000
ACCOUNT_RECORDS, CHARACTER_RECORDS, ENTRIES, ITEM_RECORD = 0x304c, 0x3660, 0x30, 0x38
EXTREMES = [0, 1, -1, 0x7FFFFFFF, -0x80000000, 0x7FFFFFFE, -0x7FFFFFFF]


def hook(mem, va, target):
    mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", target) + b"\xff\xe0"


def tag_array(b, o):
    n, off = struct.unpack_from("<qq", b, o)
    return n, o + 8 + off + 0x10


def definitions():
    p, c = PROGRESSIONS.read_bytes(), CATEGORIES.read_bytes()
    n, s = tag_array(p, 8)
    progs = []
    for i in range(n):
        r = s + 0x38 * i
        sn, ss = tag_array(p, r + 8)
        pn, _ = tag_array(p, r + 0x18)
        costs = [struct.unpack_from("<i", p, ss + 8 * k)[0] for k in range(sn)]
        progs.append({"scope": p[r + 4], "repeats": p[r + 5] != 0, "slot": struct.unpack_from("<h", p, r + 0x30)[0],
                      "costs": costs, "policies": pn})
    n, s = tag_array(c, 8)
    cats = []
    for i in range(n):
        r = s + 0x28 * i
        pn, ps = tag_array(c, r + 8)
        cn, _ = tag_array(c, r + 0x18)
        cats.append({"progressions": [struct.unpack_from("<h", c, ps + 2 * k)[0] for k in range(pn)], "counters": cn})
    return p, c, progs, cats


def unlocks(rng):
    flags = [rng.choice((0, 0, 0, 1, 2, 2, 3)) for _ in range(0x2000)]
    counters = [rng.choice(EXTREMES + [rng.randrange(-5, 40)] * 6 + [rng.getrandbits(32) - (1 << 31)])
                for _ in range(0x800)]
    return {"flags": flags, "counters": counters}


def bound(prog):
    """On a repeating table each point of a grant can be a step, and every step walks the table from the start
    (B0204): keep the ranks such a record can reach in the thousands."""
    return 2000 * max(prog["costs"][-1], 1) if prog.get("repeats") and prog["costs"] else None


def total(rng, prog):
    full = sum(max(c, 0) for c in prog["costs"])
    if bound(prog):
        return rng.choice([0, rng.randrange(0, full + 2), rng.randrange(0, bound(prog)), rng.randrange(-100, 100)])
    return rng.choice([0, 0, rng.randrange(0, full + 2), rng.randrange(0, full + 2), full, full + rng.randrange(9999),
                       rng.randrange(-100, 100), rng.choice(EXTREMES)])


def record(rng, progs, index):
    prog = progs[index] if 0 <= index < len(progs) else {"costs": [100]}
    acc = lambda: rng.choice([0, 0, rng.randrange(0, 50000), rng.randrange(-50, 50), rng.choice(EXTREMES)])
    return {"total": total(rng, prog), "accumulator_a": acc(), "accumulator_b": acc(), "progression": index}


def case(rng, progs, cats):
    weighted = [i for i, c in enumerate(cats) if len(c["progressions"]) > 1 or c["counters"]
                or any(progs[p]["policies"] for p in c["progressions"])]
    category = rng.choice(weighted) if rng.random() < 0.6 else rng.randrange(len(cats))
    mine = cats[category]["progressions"]
    by_scope = {s: [p for p in mine if progs[p]["scope"] == s] for s in (0, 1, 2)}
    pick = lambda scope: (rng.choice(by_scope[scope]) if by_scope[scope] and rng.random() < 0.7
                          else rng.choice([-1, rng.randrange(len(progs))]))
    account = [record(rng, progs, rng.randrange(len(progs))) for _ in range(4)]
    for p in by_scope[0]:
        if rng.random() < 0.85:
            account[progs[p]["slot"]] = record(rng, progs, p)
    character = [record(rng, progs, pick(1)) for _ in range(rng.choice([0, 1, 3, 8, rng.randrange(40)]))]
    items = [[rng.getrandbits(64), rng.random() < 0.4, record(rng, progs, pick(2))]
             for _ in range(rng.choice([0, 1, 4, rng.randrange(33)]))]
    ids = [i[0] for i in items]
    snapshot_items = [rng.choice(ids) if ids and rng.random() < 0.7 else rng.getrandbits(64)
                      for _ in range(rng.choice([0, 0, 1, 3, rng.randrange(21)]))]
    budgets = []
    for _ in range(rng.choice([0, 0, 1, 2, rng.randrange(9)])):
        kind = rng.choice([k for k, n in ((0, 4), (1, len(character)), (2, len(items))) if n])
        index = rng.randrange((4, len(character), len(items))[kind])
        budgets.append([kind, index, rng.choice([-1, 0, 1, 2, rng.randrange(-3, 50), rng.choice(EXTREMES)])])
    amount = rng.choice([rng.randrange(1, 20000)] * 5 + [rng.randrange(1, 500000), rng.randrange(-20000, 0),
                                                          rng.randrange(-50, 50)] + EXTREMES)
    limits = [bound(progs[p]) for p in mine if bound(progs[p])]
    if limits and abs(amount) > min(limits):
        amount = rng.choice([1, -1]) * rng.randrange(min(limits) + 1)
    return {"category": category, "amount": amount, "account": account, "character": character, "items": items,
            "snapshot_items": snapshot_items, "budgets": budgets}


def pack_record(buf, at, r):
    struct.pack_into("<iiihxx", buf, at, r["total"], r["accumulator_a"], r["accumulator_b"], r["progression"])


def read_record(buf, at):
    t, a, b, p = struct.unpack_from("<iiih", buf, at)
    return {"total": t, "accumulator_a": a, "accumulator_b": b, "progression": p}


def run_original(lib, mem, buf, base, state, c):
    buf[PROFILE + 4:PROFILE + 4 + 0x2000] = bytes(state["flags"])
    buf[PROFILE + 4 + 0x2000:PROFILE + 4 + 0x4000] = struct.pack("<2048i", *state["counters"])
    for i, r in enumerate(c["account"]):
        pack_record(buf, ACCOUNT + ACCOUNT_RECORDS + 0x10 * i, r)
    struct.pack_into("<i", buf, CHARACTER + CHARACTER_RECORDS, len(c["character"]))
    for i, r in enumerate(c["character"]):
        pack_record(buf, CHARACTER + CHARACTER_RECORDS + 4 + 0x10 * i, r)
    for i, (id_, equipped, r) in enumerate(c["items"]):
        struct.pack_into("<Q", buf, CHARACTER + ENTRIES + 0x20 * i + 0x10, id_)
        buf[EQUIPPED + i] = int(equipped)
        pack_record(buf, ITEMS + 0x80 * i + ITEM_RECORD, r)
    struct.pack_into("<i", buf, SNAPSHOT, len(c["snapshot_items"]))
    for k, id_ in enumerate(c["snapshot_items"]):
        struct.pack_into("<Q", buf, SNAPSHOT + 8 + 8 * k, id_)
    struct.pack_into("<i", buf, SNAPSHOT + 0xa8, len(c["budgets"]))
    for k, (kind, index, budget) in enumerate(c["budgets"]):
        at = (ACCOUNT + ACCOUNT_RECORDS + 0x10 * index, CHARACTER + CHARACTER_RECORDS + 4 + 0x10 * index,
              ITEMS + 0x80 * index + ITEM_RECORD)[kind]
        struct.pack_into("<Qi", buf, SNAPSHOT + 0xb0 + 0x10 * k, base + at, budget)
    r = lib.probe_grant(mem.addr + 0x274230, len(c["items"]), c["category"] & 0xffff, c["amount"])
    count, trapped = r & 0xFFFFFFFF, bool(r >> 32 & 1)
    log = (C.c_uint64 * (3 * min(count, LOGGED))).from_address(lib.probe_log())
    events = [[log[3 * k], log[3 * k + 1], C.c_int32(log[3 * k + 2]).value] for k in range(min(count, LOGGED))]
    return {"trapped": trapped, "events_total": count, "events": events,
            "account": [read_record(buf, ACCOUNT + ACCOUNT_RECORDS + 0x10 * i) for i in range(4)],
            "character": [read_record(buf, CHARACTER + CHARACTER_RECORDS + 4 + 0x10 * i)
                          for i in range(len(c["character"]))],
            "items": [read_record(buf, ITEMS + 0x80 * i + ITEM_RECORD) for i in range(len(c["items"]))]}


def run_rust(tmp, states, cases, expressions):
    (tmp / "cases.json").write_text(json.dumps({"unlocks": states, "cases": cases, "expressions": expressions}))
    env = {**__import__("os").environ, "D1_PROGRESSION_REPLAY": str(tmp)}
    subprocess.run(["cargo", "test", "--release", "--quiet", "--manifest-path", str(ROOT / "backend/Cargo.toml"),
                    "progression::tests::replay_cases", "--", "--ignored", "--exact"], env=env, check=True,
                   stdout=subprocess.DEVNULL)
    return json.loads((tmp / "results.json").read_text())


def main(eboot):
    rng = random.Random(274230)
    ptag, ctag, progs, cats = definitions()
    with replay.tempdir() as tmp:
        tmp = pathlib.Path(tmp)
        lib = replay.build("backend_progression_probe.cpp", tmp)
        for name in ("probe_mem", "probe_log", "probe_hook", "probe_grant", "probe_expression"):
            getattr(lib, name).restype = C.c_uint64
        lib.probe_expression.argtypes = [C.c_uint64, C.c_char_p, C.c_char_p]
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_grant.argtypes = [C.c_uint64, C.c_int32, C.c_uint32, C.c_int32]
        lib.probe_setup.argtypes = [C.c_char_p, C.c_char_p, C.c_uint64, C.c_uint64, C.c_uint64]
        base = lib.probe_mem()
        buf = (C.c_uint8 * 0x20000).from_address(base)
        with replay.map_image(eboot) as mem:
            for i, va in HOOKS.items():
                hook(mem, va, lib.probe_hook(i))
            struct.pack_into("<Q", mem.view, INVENTORY_VTABLE_NEXT, lib.probe_hook(2))
            for slot, va in RECORD_ITERATOR.items():
                struct.pack_into("<Q", mem.view, slot, mem.addr + va)
            for row, va in enumerate((0x275200, 0x275210)):
                struct.pack_into("<Q", mem.view, COMBINE_TABLE + 16 * row + 8, mem.addr + va)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))
            lib.probe_setup(ptag, ctag, mem.addr + 0x25b470, mem.addr + 0x25b3f0, mem.addr + 0x25b430)
            states = [unlocks(rng) for _ in range(STATES)]
            cases, originals = [], []
            for n in range(CASES):
                c = case(rng, progs, cats)
                c["unlocks"] = n % STATES
                cases.append(c)
                originals.append(run_original(lib, mem, buf, base, states[c["unlocks"]], c))
                if n % 1000 == 999:
                    print(f"original: {n + 1} grants", flush=True)
            expressions, expected = [], []
            state_bytes = [bytes(s["flags"]) + struct.pack("<2048i", *s["counters"]) for s in states]
            for n in range(EXPRESSIONS):
                ops = verify_unlock.program(rng)
                k = n % STATES
                blob = struct.pack("<qq", len(ops), 0x20 - 0x8 - 0x10) + b"\0" * 0x10
                blob += b"".join(struct.pack("<bxxxI", code, operand) for code, operand in ops)
                r = lib.probe_expression(mem.addr + 0x28e590, state_bytes[k], blob)
                expected.append(None if r >> 32 else C.c_int32(r & 0xFFFFFFFF).value)
                expressions.append([k, [[code, C.c_int32(operand).value] for code, operand in ops]])
        rust = run_rust(tmp, states, cases, expressions)
        if rust["expressions"] != expected:
            first = next(i for i, (a, b) in enumerate(zip(expected, rust["expressions"])) if a != b)
            raise AssertionError(("expression", first, expressions[first], expected[first], rust["expressions"][first]))
        print(f"unlock expressions: {EXPRESSIONS} programs identical to the original "
              f"({sum(1 for e in expected if e)} nonzero, {expected.count(None)} trapped)", flush=True)
        rust = rust["grants"]
    changed = reached = counters = traps = 0
    for n, (c, o, r) in enumerate(zip(cases, originals, rust)):
        if o["trapped"] or r["trapped"]:
            if o["trapped"] != r["trapped"]:
                raise AssertionError((n, "trap", o["trapped"], r["trapped"]))
            traps += 1
            continue
        events = [[e[0], e[1], e[2]] for e in r["events"]]
        for key in ("account", "character", "items"):
            if o[key] != r[key]:
                raise AssertionError((n, key, c, o[key], r[key]))
        if o["events_total"] != len(events) or o["events"] != events[:LOGGED]:
            raise AssertionError((n, "events", c, o["events_total"], len(events), o["events"][:12], events[:12]))
        changed += any(o[k] != c[k] for k in ("account", "character")) or o["items"] != [i[2] for i in c["items"]]
        reached += any(e[0] == 1 for e in events)
        counters += any(e[0] == 2 for e in events)
    print(f"backend progression: {CASES} grants on the real definitions identical to the original chain "
          f"({changed} changed records, {reached} reached ranks, {counters} added counters, {traps} trapped)",
          flush=True)
    if not (changed and reached and counters):
        raise AssertionError("the cases did not reach every effect")


if __name__ == "__main__":
    main(sys.argv[1])
