"""The backend's ability slots (backend/src/grid_slots.rs) against the original client.

The original 00284290 (talent grid instance: compute member 1, the five ability slots) runs with everything it
calls: the slot iterators (00283000 builds the mask with the iterator of vtable 0190fec0, then walks with the one
of vtable 0190ff20: 00282660, 00282790, 00282eb0, 00282be0, 00283260), the variant pick (00284240), the
reference chain (00285e60) and the place resolver (00285fd0). It reads the real subclass grid tags
(analysis/ps4-0133/investment/grids/, from tools/packages/talent_grids.py); only the definitions manager is stood
in for (backend_slots_probe.cpp). The empty slot the client keeps at 0295b53c is set to {-1, -1, -1}
(grid_slots::EMPTY, the value read in the game; docs/backend-accounts.md, "Ability slots").

Each case is an instance of one of the nine grids with random node bytes (each 0 or a step count up to the
node's), roll bytes and slots it had (empty, a place of the grid, or any in-bounds place); for real grids the
Rust also checks that talent_grids.tsv gives what the tag holds. The real grids have one step and one variant per
node, so as many cases again run on synthetic grid tags with several steps, variants, rolls and reference chains. The same cases go to
the Rust (`cargo test grid_slots::tests::replay_cases`, D1_SLOTS_REPLAY), which must give the same five slots,
and fail where the original faults.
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

# Checks the backend against the original, not a reconstruction in src/: it covers no function's record.
FUNCTIONS = []
ROOT = pathlib.Path(__file__).resolve().parents[2]
INVESTMENT = ROOT / "analysis/ps4-0133/investment"
DEFINITIONS_MANAGER = 0x25a550
# The iterators' vtables (relative relocations the mapped image lacks): advance, entry count, filter, find next.
VTABLES = {0x190fe00: (0x282580, 0, 0, 0x282790), 0x190fec0: (0x282580, 0x282eb0, 0x282be0, 0x282790),
           0x190ff20: (0x282580, 0x282eb0, 0x283260, 0x282790)}
STACK_GUARD = 0x01a1f100
EMPTY_READY, EMPTY = 0x0295b53b, 0x0295b53c  # 01017af0's flag and the empty slot it copies
SLOTS, GRID, NODES, ROLLS, CHOICE = 0x10, 0x20, 0x22, 0x46, 0x4e
CASES = 40000
SYNTHETIC = 40000
SYNTHETIC_ROW = (1 << 64) - 1  # the Rust's usize::MAX: the case's own grid


def tag_array(b, o):
    n, off = struct.unpack_from("<qq", b, o)
    return n, o + 8 + off + 0x10


def definition(blob):
    """A grid tag's nodes as the Rust takes them: {steps, roll, variants, slots: [[step, variant, entries]]}."""
    n, s = tag_array(blob, 0x10)
    nodes = []
    for i in range(n):
        node = s + 0x40 * i
        steps, first = tag_array(blob, node + 0x18)
        rel, = struct.unpack_from("<q", blob, node + 0x28)
        d = {"steps": steps, "roll": struct.unpack_from("<b", blob, node + 0x28 + rel)[0] if rel else None,
             "variants": [], "slots": []}
        for k in range(steps):
            variants, v0 = tag_array(blob, first + 0x90 * k)
            d["variants"].append(variants)
            for v in range(variants):
                count, e0 = tag_array(blob, v0 + 0x58 * v)
                entries = [list(struct.unpack_from("<bbbbb", blob, e0 + 0x10 * e + 8)) for e in range(count)]
                d["slots"].append([k, v, [[e[3], e[4], e[0], e[1], e[2]] for e in entries]])
        nodes.append(d)
    return nodes


def grids():
    """[(row, tag bytes, definition)] of the grids with slots."""
    rows = {}
    for line in (INVESTMENT / "talent_grids.tsv").read_text().splitlines()[2:]:
        f = line.split("\t")
        rows[f[2]] = int(f[0])
    return [(rows[p.stem], p.read_bytes(), definition(p.read_bytes()))
            for p in sorted((INVESTMENT / "grids").glob("*.bin"))]


def synthetic(rng):
    """A grid tag with what the real subclass grids lack: several steps (in order, or picked by a roll), several
    variants (picked by a roll byte, or the last), several entries, references in chains (to earlier nodes only:
    the client follows a cycle forever) and repeated ids. At most 36 entries: 00284290 keeps 36 places."""
    nodes, total = [], 0
    for i in range(rng.randint(1, 12)):
        steps = rng.choice([0, 1, 1, 1, 2, 3])
        roll = rng.choice([None, None, -1] + list(range(8)))
        if steps == 1 and roll not in (None, -1):
            variants = [rng.randint(1, 3)]  # (a rolled single step divides by its variant count)
        else:
            variants = [rng.choice([0, 1, 1, 2, 3]) for _ in range(steps)]
        slots = []
        for k, vs in enumerate(variants):
            for v in range(vs):
                entries = []
                for e in range(rng.choice([0, 1, 1, 2, 3]) if total < 33 else 0):
                    total += 1
                    ref = [-1, -1, -1]
                    if i and rng.random() < 0.4:
                        ref = [rng.randrange(i), rng.randrange(3), rng.randrange(3)]
                    entries.append([rng.choice([-1, -1] + list(range(8))), rng.randrange(5), *ref])
                slots.append([k, v, entries])
        nodes.append({"steps": steps, "roll": roll, "variants": variants, "slots": slots})
    # the tag: grid, nodes (0x40), roll bytes, steps (0x90), variants (0x58), entries (0x10)
    blob = bytearray(0x40)
    def place(size):
        at = len(blob)
        blob.extend(bytes(size))
        return at
    def array(at, count, data):
        struct.pack_into("<qq", blob, at, count, data - at - 0x18)
    n0 = place(0x40 * len(nodes))
    array(0x10, len(nodes), n0)
    for i, d in enumerate(nodes):
        node = n0 + 0x40 * i
        struct.pack_into("<I", blob, node + 0x38, 0x811C9DC5)
        if d["roll"] is not None:
            r = place(8)
            struct.pack_into("<b", blob, r, d["roll"])
            struct.pack_into("<q", blob, node + 0x28, r - node - 0x28)
        s0 = place(0x90 * d["steps"])
        array(node + 0x18, d["steps"], s0)
        for k, vs in enumerate(d["variants"]):
            v0 = place(0x58 * vs)
            array(s0 + 0x90 * k, vs, v0)
            for kk, v, entries in d["slots"]:
                if kk == k:
                    e0 = place(0x10 * len(entries))
                    array(v0 + 0x58 * v, len(entries), e0)
                    for e, (id_, slot, a, b, c) in enumerate(entries):
                        struct.pack_into("<bbbbb", blob, e0 + 0x10 * e + 8, a, b, c, id_, slot)
    assert definition(bytes(blob)) == nodes
    return bytes(blob), nodes


def case(rng, row, nodes):
    full = rng.random() < 0.1
    bytes_ = [(d["steps"] if full else rng.choice([0, 0, rng.randint(1, d["steps"])])) if d["steps"] else 0
              for d in nodes]
    places = [(i, k, e) for i, d in enumerate(nodes) for k, v, entries in d["slots"] for e in range(len(entries))]

    def place():
        r = rng.random()
        if r < 0.5:
            return [-1, -1, -1]
        if r < 0.8 and places:
            return list(rng.choice(places))
        i = rng.randrange(len(nodes))
        return [i, rng.randrange(max(nodes[i]["steps"], 1)), rng.randrange(3)]
    return {"grid": row, "def": nodes, "nodes": bytes_ + [0] * (36 - len(bytes_)), "rolls": [rng.randrange(256) for _ in range(8)],
            "had": [place() for _ in range(5)], "choice": rng.randrange(4)}


def run_original(lib, mem, blob, c):
    inst = (C.c_uint8 * 0x50)()
    rng = random.Random(c["grid"] ^ c["rolls"][0])
    for i in range(0x50):  # what 00284290 must leave alone
        inst[i] = rng.randrange(256)
    for k, p in enumerate(c["had"]):
        struct.pack_into("<bbb", inst, SLOTS + 3 * k, *p)
    struct.pack_into("<h", inst, GRID, min(c["grid"], 0x7ffe))
    inst[NODES:NODES + 36] = bytes(c["nodes"])
    inst[ROLLS:ROLLS + 8] = bytes(c["rolls"])
    inst[CHOICE] = c["choice"]
    before = bytes(inst)
    if lib.probe_slots(mem.addr + 0x284290, blob, inst):
        return None
    after = bytes(inst)
    if before[:SLOTS] != after[:SLOTS] or before[SLOTS + 15:] != after[SLOTS + 15:]:
        raise AssertionError(("the original changed more than the slots", c))
    return [list(struct.unpack_from("<bbb", after, SLOTS + 3 * k)) for k in range(5)]


def run_rust(tmp, cases):
    (tmp / "cases.json").write_text(json.dumps(cases))
    env = {**os.environ, "D1_SLOTS_REPLAY": str(tmp)}
    subprocess.run(["cargo", "test", "--release", "--quiet", "--manifest-path", str(ROOT / "backend/Cargo.toml"),
                    "grid_slots::tests::replay_cases", "--", "--ignored", "--exact"], env=env, check=True,
                   stdout=subprocess.DEVNULL)
    return json.loads((tmp / "results.json").read_text())


def main(eboot):
    rng = random.Random(284290)
    table = grids()
    assert len(table) == 9, len(table)
    with replay.tempdir() as tmp:
        tmp = pathlib.Path(tmp)
        lib = replay.build("backend_slots_probe.cpp", tmp)
        lib.probe_manager.restype = C.c_uint64
        lib.probe_slots.argtypes = [C.c_uint64, C.c_char_p, C.c_void_p]
        with replay.map_image(eboot) as mem:
            mem[DEFINITIONS_MANAGER:DEFINITIONS_MANAGER + 12] = (b"\x48\xb8" + struct.pack("<Q", lib.probe_manager())
                                                                 + b"\xff\xe0")
            for vt, fns in VTABLES.items():
                for k, va in enumerate(fns):
                    struct.pack_into("<Q", mem.view, vt + 8 * k, mem.addr + va if va else 0)
            guard = C.c_uint64(0x5151)
            struct.pack_into("<Q", mem.view, STACK_GUARD, C.addressof(guard))
            mem[EMPTY_READY] = 1
            mem[EMPTY:EMPTY + 3] = b"\xff\xff\xff"
            cases, originals = [], []
            for n in range(CASES):
                row, blob, nodes = table[n % len(table)]
                c = case(rng, row, nodes)
                cases.append(c)
                originals.append(run_original(lib, mem, blob, c))
            for n in range(SYNTHETIC):
                if n % 8 == 0:
                    blob, nodes = synthetic(rng)
                c = case(rng, SYNTHETIC_ROW, nodes)
                cases.append(c)
                originals.append(run_original(lib, mem, blob, c))
        rust = run_rust(tmp, cases)
    for part, (lo, hi) in (("the 9 subclass grids", (0, CASES)), ("synthetic grids", (CASES, CASES + SYNTHETIC))):
        filled = changed = faults = 0
        for n in range(lo, hi):
            c, o, r = cases[n], originals[n], rust[n]
            if o != r:
                raise AssertionError((n, c, o, r))
            if o is None:
                faults += 1
                continue
            filled += all(p != [-1, -1, -1] for p in o)
            changed += o != c["had"]
        print(f"backend slots: {hi - lo} instances of {part} identical to the original "
              f"({filled} with five slots filled, {changed} changed, {faults} faulted)", flush=True)
        if not (filled and changed):
            raise AssertionError("the cases did not fill or change slots")


if __name__ == "__main__":
    main(sys.argv[1])
