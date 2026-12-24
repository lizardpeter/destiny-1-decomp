#!/usr/bin/env python3
"""The squad table: each squad row's member cells, spawn data and named actors; and each AI objective's tasks.

    python3 -I tools/packages/squads.py <eboot.bin> <packages dir> [out dir]

A squad row's host definition (sensor_bundles.py) names its squad definition 0x28 bytes after the start of
its sensor head: a tag of class 0x808012d9, the template the client's squad component reads (001055e0):

    +0x14  u8 flags, u8 how a spawn rule is scored
    +0x20  TagArray members {u64 count, u64 offset relative to +0x28}: 0x38-byte cells
           {u32 name hash, u32, 3 x TagArray loadouts, one per difficulty (00105bf0)}
    +0x30  TagArray spawn rules (0x30 bytes each, the cell they are for at +0x28, -1 any)
    +0x40  TagArray spawn points (0x90 bytes each)

A loadout list is not a number of bodies. 001793c0 makes one body per unit of the cell's wanted count: it adds
up the entries' weights (u32 at +0x0c of each 0x10-byte entry), rolls below the sum and takes one entry. How many
bodies a cell wants comes from the host's row alone (`+0x2c` cells, `+0x30` counts; 00104990 copies them to the
component, 00102c10 spawns what is missing), so the number of cells here is what the host has to fill in.

An actor row's host definition names the squad row it belongs to 0x28 bytes after its own head, and the cell it
fills 0x0c bytes further.

An objective row's (kind 3) host definition holds its AI tasks: at head+0x28 a TagArray of name hashes, the first
the empty name, and at head+0x38 a TagArray of 0x28-byte tasks. A task's u32 at +0x0c (its influencer) is the
place of its name in the name list. A squad's row names a task by index and influencer (`+0x6c`, `+0x68`: the live
A Guardian Rises host sent 1/2, 7/6 and 5/7 for its hangar, as this table has them), and the client keeps the
squads of an objective in a list per task (001c2750).

Writes <out dir>/squads.tsv (default analysis/ps4-0133/worlds), one line per squad row (group, index):

    group  index  tag  cells  weights  rules  points  flags  members  actors

weights: per cell, the first list's weights (`1/1/0`); members: the cells' name hashes; actors: `cell:actor row`.
A bundle can be loaded as several tags that share a group, each listing a host in one or more of them. Where they
agree about a row, tag is `-`; where they do not (4 rows of 2 groups), there is a line for each, with its first tag.

Writes <out dir>/objectives.tsv too, one line per objective row: group, index, tasks (`name hash:influencer` in
task order), unused (the names of the list that no task has, written alike). Generated output: never edit either, re-run this.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sensor_bundles as sb  # noqa: E402
import tiger  # noqa: E402

SQUAD, ACTOR, OBJECTIVE = 1, 2, 3
SQUAD_STATE, ACTOR_STATE, OBJECTIVE_STATE = 0x8080071E, 0x80800868, 0x808004FA
SQUAD_DEFINITION = 0x808012D9
HEAD_TO_DEFINITION = 0x28


def head_offset(d, bundle, kind, index, a_schema):
    """Where a host definition's sensor head is."""
    name = struct.pack("<IBBH", bundle, kind, 0, index)
    i = d.find(name)
    while i >= 0:
        if i % 4 == 0 and i + 0x1C <= len(d) and struct.unpack_from("<I", d, i + 0x18)[0] == a_schema:
            return i
        i = d.find(name, i + 1)
    raise ValueError(f"no sensor head for {bundle:08x}/{kind}/{index}")


def hosts(P, d, bundle):
    """(head, host definition) of every client a bundle's lookup groups list."""
    n, at = sb.array(d, 0x30)
    for g in range(n):
        count, la = sb.array(d, at + 0x28 * g + 0x18)
        for k in range(count):
            lookup = struct.unpack_from("<I", d, la + 4 * k)[0]
            if not P.has(lookup):
                continue
            host = struct.unpack_from("<I", P.read(lookup), 0x0C)[0]
            if host == sb.NONE or not P.has(host):
                continue
            h = P.read(host)
            head = sb.sensor_head(h, bundle)
            if head:
                yield head, h


def squad_definition(d):
    """(member name hashes, first list's weights per cell, rules, points, flags) of a squad definition."""
    cells, at = sb.array(d, 0x20)
    members, weights = [], []
    for c in range(cells):
        e = at + 0x38 * c
        members.append(struct.unpack_from("<I", d, e)[0])
        n, entries = sb.array(d, e + 8)
        weights.append(tuple(struct.unpack_from("<I", d, entries + 0x10 * i + 0x0C)[0] for i in range(n)))
    return tuple(members), tuple(weights), sb.array(d, 0x30)[0], sb.array(d, 0x40)[0], struct.unpack_from("<H", d, 0x14)[0]


def objective_tasks(h, head):
    """(name hash, influencer) of each task of an objective row's host definition."""
    names, name_at = sb.array(h, head + 0x28)
    count, at = sb.array(h, head + 0x38)
    out = []
    for i in range(count):
        influencer = struct.unpack_from("<I", h, at + 0x28 * i + 0x0C)[0]
        if not 0 < influencer < names:
            raise ValueError(f"task {i}: influencer {influencer} of {names} names")
        out.append((struct.unpack_from("<I", h, name_at + 4 * influencer)[0], influencer))
    return tuple(out)


def unused_names(h, head):
    """(name hash, place) of each name in an objective's list that no task of it has; the first, empty one aside."""
    names, name_at = sb.array(h, head + 0x28)
    used = {influencer for _, influencer in objective_tasks(h, head)}
    return tuple((struct.unpack_from("<I", h, name_at + 4 * i)[0], i) for i in range(1, names) if i not in used)


def read_bundle(P, tag, squads, actors, objectives):
    """Add a bundle tag's squads to {(group, index): {definition: first tag}} and its actors to
    {(group, squad): {actor row: cell}}, its objectives to {(group, index): (tasks, unused names)}."""
    d = P.read(tag)
    bundle = struct.unpack_from("<I", d, 0x0C)[0]
    for (kind, index, _, _), h in hosts(P, d, bundle):
        if kind == SQUAD:
            at = head_offset(h, bundle, SQUAD, index, SQUAD_STATE) + HEAD_TO_DEFINITION
            t = struct.unpack_from("<I", h, at)[0]
            if P.entry(t).reference != SQUAD_DEFINITION:
                raise ValueError(f"{bundle:08x}/1/{index}: {t:08x} is not a squad definition")
            squads.setdefault((bundle, index), {}).setdefault(squad_definition(P.read(t)), tag)
        elif kind == ACTOR:
            at = head_offset(h, bundle, ACTOR, index, ACTOR_STATE) + HEAD_TO_DEFINITION
            group, k, _, squad = struct.unpack_from("<IBBH", h, at)
            cell = struct.unpack_from("<i", h, at + 0x0C)[0]
            if group == bundle and k == SQUAD:
                if actors.setdefault((bundle, squad), {}).setdefault(index, cell) != cell:
                    raise ValueError(f"{bundle:08x}/2/{index}: two tags put it in different cells")
        elif kind == OBJECTIVE:
            head = head_offset(h, bundle, OBJECTIVE, index, OBJECTIVE_STATE)
            tasks = (objective_tasks(h, head), unused_names(h, head))
            if objectives.setdefault((bundle, index), tasks) != tasks:
                raise ValueError(f"{bundle:08x}/3/{index}: two tags give it different tasks")


def lines(squads, actors):
    for (bundle, index), definitions in sorted(squads.items()):
        named = " ".join(f"{c}:{a}" for c, a in sorted((c, a) for a, c in actors.get((bundle, index), {}).items()))
        for (members, weights, rules, points, flags), tag in sorted(definitions.items(), key=lambda x: x[1]):
            yield "\t".join([
                f"0x{bundle:08x}", str(index), f"0x{tag:08x}" if len(definitions) > 1 else "-", str(len(members)),
                " ".join("/".join(map(str, w)) or "-" for w in weights) or "-", str(rules), str(points),
                f"{flags:04x}", " ".join(f"{m:08x}" for m in members) or "-", named or "-"])


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    P = tiger.Packages(sys.argv[2], eboot=sys.argv[1])
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else Path(__file__).resolve().parents[2] / "analysis/ps4-0133/worlds"
    squads, actors, objectives = {}, {}, {}
    for tag in sorted(set(sb.bundle_tags(P))):
        read_bundle(P, tag, squads, actors, objectives)
    text = list(lines(squads, actors))
    out.mkdir(parents=True, exist_ok=True)
    (out / "squads.tsv").write_text("# GENERATED by tools/packages/squads.py. Do not edit.\n"
                                    "group\tindex\ttag\tcells\tweights\trules\tpoints\tflags\tmembers\tactors\n" + "\n".join(text) + "\n")
    (out / "objectives.tsv").write_text("# GENERATED by tools/packages/squads.py. Do not edit.\ngroup\tindex\ttasks\tunused\n" + "".join(
        f"0x{b:08x}\t{i}\t" + "\t".join(" ".join(f"{n:08x}:{f}" for n, f in of) or "-" for of in both) + "\n"
        for (b, i), both in sorted(objectives.items())))
    print(f"{len(objectives)} objective rows, {sum(len(t) for t, _ in objectives.values())} tasks -> {out / 'objectives.tsv'}")
    print(f"{len(squads)} squad rows, {sum(len(a) for a in actors.values())} named actors -> {out / 'squads.tsv'}")


if __name__ == "__main__":
    main()
