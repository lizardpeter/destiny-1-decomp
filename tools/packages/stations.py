#!/usr/bin/env python3
"""The station table: where each AI objective's tasks send their squads, and where each squad comes into being.

    python3 -I tools/packages/stations.py <eboot.bin> <packages dir> [out dir]

A task of an objective (squads.py) holds firing area sets: at its +0x10 their number and at +0x18 the offset (from
there, past a 16-byte header) of 0x24-byte entries, whose +0x1c names a set's row (kind 42) by group, kind and index.
A set's row has no client definition of its own. A host definition (class 0x80800861) of its bundle lists the sets and
the areas they are made of, each array after the usual 16-byte header {u64 count, u32 class, u32}:

    class 0x80801330, 0x20 bytes: {u64 offset of the row's name, u32 the set's row, u32, TagArray of 8-byte members}
    class 0x8080148c, 0x80 bytes: {u64 offset of the row's name, u32 the area's row (kind 41), u32,
                                   4 x f32 lowest corner, 4 x f32 highest corner, ... its outline}

A set's member is {u32, u32 the area's place in the definition's area array}.

A squad's spawn points are in its definition (squads.py), 0x90 bytes each, the position first.

Writes <out dir>/stations.tsv (default analysis/ps4-0133/worlds), one line per task, in task order:

    group  index  task  areas      an objective row, the task's place in it, `x y z x y z` lowest and highest corners, `;` between

and <out dir>/spawns.tsv, one line per squad row that has spawn points: group, index, `x y z`, `;` between.
A task without a set, or whose sets no definition lists, has `-`. Generated output: never edit either, re-run this.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import nav_points  # noqa: E402
import sensor_bundles as sb  # noqa: E402
import squads  # noqa: E402
import tiger  # noqa: E402

FIRING_AREA_SET = 42
SETS, AREAS = 0x80801330, 0x8080148C


def firing_area_sets(h):
    """(row, areas) of each firing area set a host definition lists; an area is its lowest and highest corner."""
    areas = [[struct.unpack_from("<3f", h, e + at) for at in (0x10, 0x20)] for entries in nav_points.arrays(h, AREAS, 0x80) for e in entries]
    for entries in nav_points.arrays(h, SETS, 0x20):
        for e in entries:
            count, at = sb.array(h, e + 0x10)
            yield struct.unpack_from("<I", h, e + 8)[0], [areas[struct.unpack_from("<I", h, at + 8 * i + 4)[0]] for i in range(count)]


def task_sets(h, head):
    """Of each task of an objective row's host definition, its firing area sets as (group, row)."""
    count, at = sb.array(h, head + 0x38)
    for i in range(count):
        n, sets = sb.array(h, at + 0x28 * i + 0x10)
        rows = [struct.unpack_from("<IBBH", h, sets + 0x24 * k + 0x1C) for k in range(n)]
        yield [(group, index) for group, kind, _, index in rows if kind == FIRING_AREA_SET]


def spawn_points(d):
    """The positions of a squad definition's spawn points."""
    count, at = sb.array(d, 0x40)
    return [struct.unpack_from("<3f", d, at + 0x90 * i) for i in range(count)]


def read_bundle(P, tag, sets, tasks, spawns, seen):
    """Add a bundle tag's firing area sets to {(group, row): areas}, its objectives' tasks to {(group, index): [sets]} and
    its squads' spawn points to {(group, index): [position]}."""
    d = P.read(tag)
    bundle = struct.unpack_from("<I", d, 0x0C)[0]
    n, at = sb.array(d, 0x30)
    for g in range(n):
        count, la = sb.array(d, at + 0x28 * g + 0x18)
        for k in range(count):
            lookup = struct.unpack_from("<I", d, la + 4 * k)[0]
            if not P.has(lookup):
                continue
            host = struct.unpack_from("<I", P.read(lookup), 0x0C)[0]
            if host == sb.NONE or (bundle, host) in seen or not P.has(host):
                continue
            seen.add((bundle, host))
            h = P.read(host)
            for row, areas in firing_area_sets(h):
                sets.setdefault((bundle, row), areas)
            head = sb.sensor_head(h, bundle)
            if head and head[0] == squads.OBJECTIVE:
                at_head = squads.head_offset(h, bundle, squads.OBJECTIVE, head[1], squads.OBJECTIVE_STATE)
                tasks.setdefault((bundle, head[1]), list(task_sets(h, at_head)))
            elif head and head[0] == squads.SQUAD:
                at_head = squads.head_offset(h, bundle, squads.SQUAD, head[1], squads.SQUAD_STATE)
                t = struct.unpack_from("<I", h, at_head + squads.HEAD_TO_DEFINITION)[0]
                spawns.setdefault((bundle, head[1]), spawn_points(P.read(t)))


def places(ps):
    """Positions as text; the same one is written once."""
    return ";".join(dict.fromkeys(" ".join(f"{v:.1f}" for v in p) for p in ps))


def lines(sets, tasks):
    for (group, index), of in sorted(tasks.items()):
        for task, rows in enumerate(of):
            areas = [lo + hi for row in rows for lo, hi in sets.get(row, [])]
            yield f"0x{group:08x}\t{index}\t{task}\t{places(areas) or '-'}"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    P = tiger.Packages(sys.argv[2], eboot=sys.argv[1])
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else Path(__file__).resolve().parents[2] / "analysis/ps4-0133/worlds"
    sets, tasks, spawns, seen = {}, {}, {}, set()
    for tag in sorted(set(sb.bundle_tags(P))):
        read_bundle(P, tag, sets, tasks, spawns, seen)
    out.mkdir(parents=True, exist_ok=True)
    note = "# GENERATED by tools/packages/stations.py. Do not edit.\n"
    text = list(lines(sets, tasks))
    (out / "stations.tsv").write_text(note + "group\tindex\ttask\tareas\n" + "\n".join(text) + "\n")
    placed = [f"0x{g:08x}\t{i}\t{places(ps)}" for (g, i), ps in sorted(spawns.items()) if ps]
    (out / "spawns.tsv").write_text(note + "group\tindex\tpoints\n" + "\n".join(placed) + "\n")
    print(f"{len(sets)} firing area sets; {len(text)} tasks, {sum(1 for t in text if t[-1] != '-')} with areas -> {out / 'stations.tsv'}")
    print(f"{len(placed)} of {len(spawns)} squads with spawn points -> {out / 'spawns.tsv'}")


if __name__ == "__main__":
    main()
