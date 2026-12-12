"""The backend's new talent grid instances (backend/src/grid_init.rs) against the original client.

The original grid instance init (00283b20) runs with everything it calls: the auto-activation (00283da0), the
exclusive set check (00284ca0), the rank of the instance's own progression record (00274e30, on the real
progression table from analysis/ps4-0133/investment/tags/ through the definitions manager's own row function
0025b430), the unlock lists and expressions (0028ea60, 0028e590 and the flag and counter readers) and the ability
slots (00284290 and its helpers). Only the definitions manager and the context's unlock state are stood in for
(backend_grid_init_probe.cpp). The instance type's default that init starts from (0295b490) and the empty slot
(0295b53c) are set to what grid_init::TEMPLATE_SLOTS and grid_slots::EMPTY hold (docs/backend-accounts.md).

The grids are the nine subclass grid tags (for these the Rust also checks that talent_grids.tsv gives what the
tag holds) and synthetic grid tags with what those lack: nodes that activate by level, by unlock or both, with
several steps in order or picked by a roll byte or at random, step levels against progressions whose rank at 0
differs, unlock lists of random expressions (verify_unlock.py's programs, traps included), exclusive sets, roll
tables, material choices and slot entries. Each case runs with a random state of the random number generator and
a random unlock state, or none. The Rust (`cargo test grid_init::tests::replay_cases`, D1_GRID_INIT_REPLAY) must
give the same instance and leave the generator in the same state, and fail where the original faults.
"""
import ctypes as C
import json
import os
import pathlib
import random
import struct
import subprocess
import sys

import replay
import verify_backend_progression as progression
import verify_backend_slots as slots
import verify_unlock

FUNCTIONS = []  # checks the backend against the original: no function's record
ROOT = pathlib.Path(__file__).resolve().parents[2]
INIT, PROGRESSION_ROW = 0x283b20, 0x25b430
HOOKS = {0: 0x25a550, 1: 0x2601f0}
TEMPLATE_READY, TEMPLATE = 0x0295b4e8, 0x0295b490
NO_SET = 0x811C9DC5
CASES = 30000
SYNTHETIC = 30000
STATES = 16


def template():
    """The 80-byte default the harness gives the instance type: a record at 0 on no progression, empty slots,
    no grid, everything else 0."""
    t = bytearray(0x50)
    struct.pack_into("<h", t, 0xc, -1)
    t[0x10:0x1f] = b"\xff" * 15
    struct.pack_into("<h", t, 0x20, -1)
    return bytes(t)


def tag_array(b, o):
    return slots.tag_array(b, o)


def expressions(b, at):
    n, s = tag_array(b, at)
    out = []
    for i in range(n):
        m, o = tag_array(b, s + 0x10 * i)
        out.append([list(struct.unpack_from("<bxxxi", b, o + 8 * k)) for k in range(m)])
    return out


def definition(blob):
    """A grid tag as the Rust takes it (the slots test's nodes plus flags, set, auto, rolls, choices, progression)."""
    nodes = slots.definition(blob)
    n, s = tag_array(blob, 0x10)
    for i, d in enumerate(nodes):
        node = s + 0x40 * i
        flags, = struct.unpack_from("<I", blob, node + 0x3C)
        group, = struct.unpack_from("<I", blob, node + 0x38)
        d["flags"], d["set"], d["auto"] = flags, None if group == NO_SET else group, None
        if flags & 7:
            steps, first = tag_array(blob, node + 0x18)
            rel, = struct.unpack_from("<q", blob, node + 0x30)
            d["auto"] = {"levels": [blob[first + 0x90 * k + 0x34] for k in range(steps)],
                         "lists": [expressions(blob, first + 0x90 * k + 0x10) for k in range(steps)],
                         "block": [blob[node + 0x30 + rel + 0x24], expressions(blob, node + 0x30 + rel)] if rel else None}
    rn, rs = tag_array(blob, 0x20)
    return {"nodes": nodes, "rolls": [blob[rs + 8 * k + 4] for k in range(rn)], "choices": blob[0x32],
            "progression": struct.unpack_from("<h", blob, 0x30)[0]}


def synthetic(rng, progressions):
    """A grid tag (and its definition) built at random; see the module's text."""
    def program():
        while True:
            ops = verify_unlock.program(rng)
            if ops:  # (an empty expression has no text in talent_grids.tsv; none ships)
                return [[op, C.c_int32(operand).value] for op, operand in ops]
    sets = [rng.getrandbits(32) | 1 for _ in range(2)]
    nodes, total = [], 0
    count = rng.randint(1, 14)
    for i in range(count):
        steps = rng.choice([1, 1, 1, 2, 3, 4])
        roll = rng.choice([None, None, -1] + list(range(8)))
        variants = [rng.randint(1, 2) for _ in range(steps)]
        flags = rng.choice([0, 1, 2, 3, 4, 4, 5, 6, 7]) | rng.choice([0, 0, 8, 0x10, 0x100])
        group = rng.choice([None, None, None, sets[0], sets[1]])
        entries_of = []
        for k in range(steps):
            for v in range(variants[k]):
                entries = []
                for e in range(rng.choice([0, 0, 1, 2]) if total < 30 else 0):
                    total += 1
                    ref = [-1, -1, -1]
                    if i and rng.random() < 0.3:
                        ref = [rng.randrange(i), 0, rng.randrange(2)]
                    entries.append([rng.choice([-1] + list(range(8))), rng.randrange(5), *ref])
                entries_of.append([k, v, entries])
        auto = None
        if flags & 7:
            auto = {"levels": [rng.choice([0, 0, 1, 2, 5, rng.randrange(256)]) for _ in range(steps)],
                    "lists": [[program() for _ in range(rng.choice([0, 0, 1, 1, 2]))] for _ in range(steps)],
                    "block": None}
            if roll is not None and steps > 1 and rng.random() < 0.4:
                auto["block"] = [rng.choice([0, 1, 3, rng.randrange(256)]),
                                 [program() for _ in range(rng.choice([0, 1, 2]))]]
        nodes.append({"steps": steps, "roll": roll, "variants": variants, "slots": entries_of, "flags": flags,
                      "set": group, "auto": auto})
    d = {"nodes": nodes, "rolls": [rng.choice([0, 1, 3, 7, 255, rng.randrange(256)]) for _ in range(rng.randint(0, 8))],
         "choices": rng.choice([0, 1, 2, 4, rng.randrange(256)]),
         "progression": rng.choice([-1] + [rng.choice(progressions) for _ in range(6)])}
    blob = bytearray(0x40)

    def place(size):
        at = len(blob)
        blob.extend(bytes(size))
        return at

    def array(at, count, data):
        struct.pack_into("<qq", blob, at, count, data - at - 0x18)

    def write_list(at, exprs):
        e0 = place(0x10 * len(exprs))
        array(at, len(exprs), e0)
        for j, ops in enumerate(exprs):
            o0 = place(8 * len(ops))
            array(e0 + 0x10 * j, len(ops), o0)
            for k, (op, operand) in enumerate(ops):
                struct.pack_into("<bxxxi", blob, o0 + 8 * k, op, operand)

    struct.pack_into("<hB", blob, 0x30, d["progression"], d["choices"])
    r0 = place(8 * len(d["rolls"]))
    array(0x20, len(d["rolls"]), r0)
    for k, m in enumerate(d["rolls"]):
        blob[r0 + 8 * k + 4] = m
    n0 = place(0x40 * len(nodes))
    array(0x10, len(nodes), n0)
    for i, nd in enumerate(nodes):
        node = n0 + 0x40 * i
        struct.pack_into("<II", blob, node + 0x38, NO_SET if nd["set"] is None else nd["set"], nd["flags"])
        if nd["roll"] is not None:
            r = place(8)
            struct.pack_into("<b", blob, r, nd["roll"])
            struct.pack_into("<q", blob, node + 0x28, r - node - 0x28)
        if nd["auto"] and nd["auto"]["block"]:
            b = place(0x28)
            struct.pack_into("<q", blob, node + 0x30, b - node - 0x30)
            blob[b + 0x24] = nd["auto"]["block"][0]
            write_list(b, nd["auto"]["block"][1])
        s0 = place(0x90 * nd["steps"])
        array(node + 0x18, nd["steps"], s0)
        for k, vs in enumerate(nd["variants"]):
            step = s0 + 0x90 * k
            if nd["auto"]:
                blob[step + 0x34] = nd["auto"]["levels"][k]
                write_list(step + 0x10, nd["auto"]["lists"][k])
            v0 = place(0x58 * vs)
            array(step, vs, v0)
            for kk, v, entries in nd["slots"]:
                if kk == k:
                    e0 = place(0x10 * len(entries))
                    array(v0 + 0x58 * v, len(entries), e0)
                    for e, (id_, slot, a, b_, c) in enumerate(entries):
                        struct.pack_into("<bbbbb", blob, e0 + 0x10 * e + 8, a, b_, c, id_, slot)
    got = definition(bytes(blob))
    assert got == d, (got, d)
    return bytes(blob), d


def run_original(lib, mem, blob, row, state, seed):
    inst = (C.c_uint8 * 0x50)()
    rng = C.c_uint32(seed)
    if lib.probe_init(mem.addr + INIT, blob, state, row, inst, C.byref(rng)):
        return None
    b = bytes(inst)
    t = template()
    kept = [range(0, 0xc), range(0xe, 0x10), range(0x1f, 0x20), range(0x4f, 0x50)]
    if any(b[i] != t[i] for r in kept for i in r) or struct.unpack_from("<h", b, 0x20)[0] != row:
        raise AssertionError(("init wrote outside what the Rust gives", b.hex()))
    return {"nodes": list(b[0x22:0x46]), "rolls": list(b[0x46:0x4e]), "choice": b[0x4e],
            "slots": [list(struct.unpack_from("<bbb", b, 0x10 + 3 * k)) for k in range(5)],
            "progression": struct.unpack_from("<h", b, 0x0c)[0], "rng": rng.value}


def run_rust(tmp, states, cases):
    (tmp / "cases.json").write_text(json.dumps({"states": states, "cases": cases}))
    env = {**os.environ, "D1_GRID_INIT_REPLAY": str(tmp)}
    subprocess.run(["cargo", "test", "--release", "--quiet", "--manifest-path", str(ROOT / "backend/Cargo.toml"),
                    "grid_init::tests::replay_cases", "--", "--ignored", "--exact"], env=env, check=True,
                   stdout=subprocess.DEVNULL)
    return json.loads((tmp / "results.json").read_text())


def main(eboot):
    rng = random.Random(0x283b20)
    ptag, _, progs, _ = progression.definitions()
    # (a repeating progression whose last step costs nothing never ends the rank walk: the client hangs)
    usable = [i for i, p in enumerate(progs) if not (p["repeats"] and p["costs"] and p["costs"][-1] <= 0)]
    real = slots.grids()
    states = [progression.unlocks(rng) for _ in range(STATES)]
    state_bytes = [bytes(s["flags"]) + struct.pack("<2048i", *s["counters"]) for s in states]
    with replay.tempdir() as tmp:
        tmp = pathlib.Path(tmp)
        lib = replay.build("backend_grid_init_probe.cpp", tmp)
        lib.probe_hook.restype = C.c_uint64
        lib.probe_hook.argtypes = [C.c_int]
        lib.probe_setup.argtypes = [C.c_char_p, C.c_uint64]
        lib.probe_init.argtypes = [C.c_uint64, C.c_char_p, C.c_char_p, C.c_int16, C.c_void_p, C.c_void_p]
        with replay.map_image(eboot) as mem:
            for i, va in HOOKS.items():
                mem[va:va + 12] = b"\x48\xb8" + struct.pack("<Q", lib.probe_hook(i)) + b"\xff\xe0"
            for vt, fns in slots.VTABLES.items():
                for k, va in enumerate(fns):
                    struct.pack_into("<Q", mem.view, vt + 8 * k, mem.addr + va if va else 0)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, slots.STACK_GUARD, C.addressof(guard))
            mem[slots.EMPTY_READY] = 1
            mem[slots.EMPTY:slots.EMPTY + 3] = b"\xff\xff\xff"
            mem[TEMPLATE_READY] = 1
            mem[TEMPLATE:TEMPLATE + 0x50] = template()
            lib.probe_setup(ptag, mem.addr + PROGRESSION_ROW)
            cases, originals = [], []
            for n in range(CASES + SYNTHETIC):
                if n < CASES:
                    row, blob, _ = real[n % len(real)]
                    d = definition(blob)
                else:
                    if (n - CASES) % 6 == 0:
                        blob, d = synthetic(rng, usable)
                    row = 0x7ffe
                k = rng.randrange(STATES + 2)
                state = state_bytes[k] if k < STATES else None
                seed = rng.getrandbits(32)
                cases.append({"grid": row if n < CASES else None, "def": d, "state": k if k < STATES else None,
                              "seed": seed})
                originals.append(run_original(lib, mem, blob, row, state, seed))
        rust = run_rust(tmp, states, cases)
    for part, (lo, hi) in (("the 9 subclass grids", (0, CASES)), ("synthetic grids", (CASES, CASES + SYNTHETIC))):
        activated = rolled = picked = faults = 0
        for n in range(lo, hi):
            c, o, r = cases[n], originals[n], rust[n]
            if o != r:
                raise AssertionError((n, c, o, r))
            if o is None:
                faults += 1
                continue
            activated += any(o["nodes"])
            rolled += any(o["rolls"])
            picked += any(b > 1 for b in o["nodes"])
        print(f"backend grid init: {hi - lo} new instances of {part} identical to the original, generator state "
              f"included ({activated} with nodes activated, {picked} past a first step, {rolled} with rolls, "
              f"{faults} faulted)", flush=True)
        if not activated:
            raise AssertionError("no case activated a node")


if __name__ == "__main__":
    main(sys.argv[1])
