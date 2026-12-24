#!/usr/bin/env python3
"""The client's talent grids: every grid an item can carry, in the order the client indexes them.

    python3 -I tools/packages/talent_grids.py <eboot.bin> <packages dir> [out.tsv]

An item instance names its grid by its row in the talent grid list (investment root +0x468, tag 80a5e227 in
analysis/ps4-0133/investment/tags/; definitions manager vtable +0x4e0 resolves a row to its grid). Each list row
is 24 bytes {u32 grid hash, 12 bytes, u32 grid tag handle, 4 bytes}. This reads every grid tag (class 0x80801963)
the list names from the packages and writes, per row (default analysis/ps4-0133/investment/talent_grids.tsv;
docs/investment.md, "Talent grids"):

    index hash tag   the list row
    nodes            the grid's nodes in order, space-separated, each `steps:roll:flags:variants:set`:
                     steps     number of steps (node +0x18)
                     roll      the node's roll byte index (i8 behind the relative offset at node +0x28; `-` when
                               the node has none: its offset is 0)
                     flags     node +0x3c (hex): bits 0-1 the node activates by the item's level, bit 2 by an
                               unlock (talent_grid_auto_activate, 00283da0)
                     variants  the first i32 of each step row (0x90 bytes each), `/`-separated: how many
                               variants the step has (00286770 picks one by roll byte % variants)
                     set       node +0x38 (hex), the node's exclusive set: of the nodes with the same value
                               one at a time is active (00284ca0 finds it; 00286130 checks a swap to
                               another); `-` for 811c9dc5, none

    stats            what the steps' variants give, space-separated, one cell per variant that gives anything:
                     `node.step.variant:bonus:entries:perks`
                     bonus     the variant's i16 at +0x48: levels of quality the item gains (00286770)
                     entries   the variant's stat entries (TagArray at variant +0x10, 0x10 bytes each; 00282c50),
                               `;`-separated `stat,fixed,min,max,roll`: i8 stat table row at +0xc, i32 fixed
                               value at +0 (0: the stat's curve is used), f32 minimum and maximum weight at
                               +4 / +8, i8 roll byte index at +0xd (-1: the minimum is the weight)
                     perks     the variant's u16 perk table rows (TagArray at variant +0x20; investment root
                               +0x4d8), `/`-separated
                     A step's variants are a TagArray at the step's start, 0x58 bytes each.

    choices          grid byte +0x32: how many material choices the grid has. Grid instance init (00283b20)
                     picks one at random into instance data +0x4e (backend: instance member 5)
    costs            what activating a step costs, space-separated, one cell per step that costs anything:
                     `node.step:sets`, the step's u16 requirement set indices (TagArray at step +0x20; the
                     client's step +0x10, 00285190), `/`-separated. With one set the step costs that set;
                     with several it costs the set the instance's choice (+0x4e) names. A set is a row of the
                     requirement set table (investment root +0x458, definitions manager vtable +0x4e8, checked
                     by 00271d30).
    slots            the variants' slot entries, for the grids whose entries name anything (an id or a reference;
                     the subclass grids), space-separated, one cell per variant with entries:
                     `node.step.variant:entries`, `;`-separated `id,slot,node,step,entry` (TagArray at variant
                     +0x00, 0x10 bytes each): i8 id at +0xb (-1: none), i8 slot at +0xc, and the i8 node / step /
                     entry at +8 / +9 / +10 of the entry this one refers to (-1: none). The ids of the entries on
                     an item's active steps fill its five ability slots (instance member 1, 00284290)
    options          what the variants change about the abilities, for every grid (an exotic's perk on a grenade, say),
                     one cell per variant with any: `node.step.variant:options`, `;`-separated `option,ability`:
                     the same slot entries' u32 hash at +0 (hex) and the i8 at +4, the id of the ability it is for,
                     -1 for one that is the character's. The character build (00288500) lists them by ability
    rolls            the grid's roll table (TagArray at +0x20, 8 bytes each), `/`-separated: the byte at +4 of each
                     row, the largest value grid instance init (00283b20) rolls for that roll byte
    progression      the grid's i16 at +0x30: the progression of the instance's own record (instance +0xc)
    activation       what activates the nodes that activate by themselves (node flags bits 0-2;
                     talent_grid_auto_activate, 00283da0), space-separated, one cell per such node:
                     `node:levels:lists:node list`
                     levels    each step's u8 at +0x34, `/`-separated: the rank of the instance's own
                               progression the step needs (flags bits 0-1)
                     lists     each step's unlock expressions (TagArray at +0x10 of 0x10-byte expressions, all of
                               which must hold, 0028ea60; flag bit 2), `/`-separated, the expressions of one
                               step `&`-separated, each `;`-separated `opcode,operand`
                     node list for a node picked at random: the level (u8 at +0x24) and expressions of the
                               block behind the relative offset at node +0x30, `level@expressions`; `-` none
    grids/<tag>.bin  those grids' tags, as stored (tests/replay/verify_backend_slots.py runs the client on them)

The nodes are a TagArray at grid +0x10, 0x40 bytes each; a node's steps are a TagArray at node +0x18. Generated
output: never edit it, re-run this.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ROOT = Path(__file__).resolve().parents[2]
INVESTMENT = ROOT / "analysis" / "ps4-0133" / "investment"
GRID_LIST = 0x80a5e227
GRID_CLASS = 0x80801963
NO_SET = 0x811C9DC5
COLUMNS = ["index", "hash", "tag", "nodes", "stats", "choices", "costs", "slots", "options", "rolls", "progression",
           "activation"]


def tag_array(data, at):
    """(count, data offset) of the TagArray at `at`."""
    count, offset = struct.unpack_from("<qq", data, at)
    return count, at + 8 + offset + 0x10


def grid_list(data):
    """[(grid hash, grid tag handle)] in row order."""
    count, start = tag_array(data, 8)
    return [(struct.unpack_from("<I", data, start + 24 * i)[0], struct.unpack_from("<I", data, start + 24 * i + 16)[0])
            for i in range(count)]


def nodes(data):
    """[(steps, roll index or None, flags, [variants of each step], exclusive set or None)] of one grid tag."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        node = start + 0x40 * i
        steps, first = tag_array(data, node + 0x18)
        rel, = struct.unpack_from("<q", data, node + 0x28)
        roll = struct.unpack_from("<b", data, node + 0x28 + rel)[0] if rel else None
        flags, = struct.unpack_from("<I", data, node + 0x3c)
        group, = struct.unpack_from("<I", data, node + 0x38)
        out.append((steps, roll, flags, [struct.unpack_from("<i", data, first + 0x90 * k)[0] for k in range(steps)],
                    None if group == NO_SET else group))
    return out


def number(x):
    """A float32 in the shortest decimal form that reads back to the same float32."""
    for digits in range(1, 10):
        text = f"{x:.{digits}g}"
        if struct.pack("<f", float(text)) == struct.pack("<f", x):
            return text
    raise ValueError(x)


def stats(data):
    """[(node, step, variant, bonus, [(stat, fixed, min, max, roll)], [perk row])] for the variants that give something."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        steps, first = tag_array(data, start + 0x40 * i + 0x18)
        for k in range(steps):
            variants, v0 = tag_array(data, first + 0x90 * k)
            for v in range(variants):
                at = v0 + 0x58 * v
                bonus, = struct.unpack_from("<h", data, at + 0x48)
                n, e0 = tag_array(data, at + 0x10)
                entries = []
                for e in range(n):
                    fixed, low, high, stat, roll = struct.unpack_from("<iffbb", data, e0 + 0x10 * e)
                    entries.append((stat, fixed, low, high, roll))
                n, p0 = tag_array(data, at + 0x20)
                perks = [struct.unpack_from("<H", data, p0 + 2 * e)[0] for e in range(n)]
                if bonus or entries or perks:
                    out.append((i, k, v, bonus, entries, perks))
    return out


def costs(data):
    """[(node, step, [requirement set index])] for the steps that cost anything."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        steps, first = tag_array(data, start + 0x40 * i + 0x18)
        for k in range(steps):
            n, s0 = tag_array(data, first + 0x90 * k + 0x20)
            if n:
                out.append((i, k, [struct.unpack_from("<H", data, s0 + 2 * e)[0] for e in range(n)]))
    return out


def slots(data):
    """[(node, step, variant, [(id, slot, node, step, entry)])] for the variants with slot entries, or [] when no
    entry of the grid has an id or a reference."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        steps, first = tag_array(data, start + 0x40 * i + 0x18)
        for k in range(steps):
            variants, v0 = tag_array(data, first + 0x90 * k)
            for v in range(variants):
                n, e0 = tag_array(data, v0 + 0x58 * v)
                entries = []
                for e in range(n):
                    node, step, entry, id_, slot = struct.unpack_from("<bbbbb", data, e0 + 0x10 * e + 8)
                    entries.append((id_, slot, node, step, entry))
                if entries:
                    out.append((i, k, v, entries))
    named = any(e[0] != -1 or e[2:] != (-1, -1, -1) for *_, entries in out for e in entries)
    return out if named else []


def options(data):
    """[(node, step, variant, [(option hash, ability)])] for the variants with slot entries that carry an option: the
    u32 at +0 (811c9dc5: none) and the i8 at +4, the id of the ability it is for (-1: the character itself)."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        steps, first = tag_array(data, start + 0x40 * i + 0x18)
        for k in range(steps):
            variants, v0 = tag_array(data, first + 0x90 * k)
            for v in range(variants):
                n, e0 = tag_array(data, v0 + 0x58 * v)
                found = [struct.unpack_from("<Ib", data, e0 + 0x10 * e) for e in range(n)]
                found = [e for e in found if e[0] != 0x811C9DC5]
                if found:
                    out.append((i, k, v, found))
    return out


def expressions(data, at):
    """The unlock expressions of the TagArray at `at` (0x10 each), each [(opcode, operand)] (8 bytes per op)."""
    n, s = tag_array(data, at)
    out = []
    for i in range(n):
        m, o = tag_array(data, s + 0x10 * i)
        out.append([struct.unpack_from("<bxxxi", data, o + 8 * k) for k in range(m)])
    return out


def activation(data):
    """[(node, [step level], [[expression] of each step], (level, [expression]) or None)] of the nodes whose
    flags make them activate by themselves (bits 0-2)."""
    count, start = tag_array(data, 0x10)
    out = []
    for i in range(count):
        node = start + 0x40 * i
        if not struct.unpack_from("<I", data, node + 0x3C)[0] & 7:
            continue
        steps, first = tag_array(data, node + 0x18)
        rel, = struct.unpack_from("<q", data, node + 0x30)
        block = (data[node + 0x30 + rel + 0x24], expressions(data, node + 0x30 + rel)) if rel else None
        out.append((i, [data[first + 0x90 * k + 0x34] for k in range(steps)],
                    [expressions(data, first + 0x90 * k + 0x10) for k in range(steps)], block))
    return out


def unlock_text(exprs):
    if any(not e for e in exprs):
        raise ValueError("an empty unlock expression (the text has no form for it)")
    return "&".join(";".join(f"{op},{operand}" for op, operand in e) for e in exprs)


def table(list_data, read):
    """The rows of talent_grids.tsv; read(handle) -> (class, grid tag bytes)."""
    rows = []
    for index, (h, tag) in enumerate(grid_list(list_data)):
        cls, blob = read(tag)
        if cls != GRID_CLASS:
            raise ValueError(f"grid {index}: tag {tag:08x} has class {cls:08x}")
        cells = [f"{steps}:{'-' if roll is None else roll}:{flags:x}:{'/'.join(map(str, variants))}:"
                 + ("-" if group is None else f"{group:08x}")
                 for steps, roll, flags, variants, group in nodes(blob)]
        gives = [f"{i}.{k}.{v}:{bonus}:" + ";".join(f"{stat},{fixed},{number(low)},{number(high)},{roll}"
                                                    for stat, fixed, low, high, roll in entries) + ":" + "/".join(map(str, perks))
                 for i, k, v, bonus, entries, perks in stats(blob)]
        paid = [f"{i}.{k}:" + "/".join(map(str, sets)) for i, k, sets in costs(blob)]
        named = [f"{i}.{k}.{v}:" + ";".join(",".join(map(str, e)) for e in entries) for i, k, v, entries in slots(blob)]
        rows.append({"index": index, "hash": h, "tag": f"{tag:08x}", "nodes": " ".join(cells), "stats": " ".join(gives),
                     "choices": blob[0x32], "costs": " ".join(paid), "slots": " ".join(named),
                     "options": " ".join(f"{i}.{k}.{v}:" + ";".join(f"{o:08x},{a}" for o, a in e) for i, k, v, e in options(blob)),
                     "rolls": "/".join(str(blob[o + 4]) for o in [tag_array(blob, 0x20)[1] + 8 * k
                                                                  for k in range(tag_array(blob, 0x20)[0])]),
                     "progression": struct.unpack_from("<h", blob, 0x30)[0],
                     "activation": " ".join(f"{i}:{'/'.join(map(str, levels))}:{'/'.join(map(unlock_text, lists))}:"
                                            + ("-" if block is None else f"{block[0]}@{unlock_text(block[1])}")
                                            for i, levels, lists, block in activation(blob)),
                     "blob": blob if named else None})
    return rows


def write(rows, out):
    lines = ["# GENERATED by tools/packages/talent_grids.py. Do not edit.", "\t".join(COLUMNS)]
    lines += ["\t".join(str(r[c]) for c in COLUMNS) for r in rows]
    Path(out).write_text("\n".join(lines) + "\n")


def main():
    import tiger
    eboot, packages = sys.argv[1], sys.argv[2]
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else INVESTMENT / "talent_grids.tsv"
    pkgs = tiger.Packages(packages, eboot)
    rows = table(pkgs.read(GRID_LIST), lambda h: (pkgs.entry(h).reference, pkgs.read(h)))
    write(rows, out)
    tags = out.parent / "grids"
    tags.mkdir(exist_ok=True)
    for old in tags.glob("*.bin"):
        old.unlink()
    for r in rows:
        if r["blob"] is not None:
            (tags / f"{r['tag']}.bin").write_bytes(r["blob"])
    print(f"{len(rows)} talent grids -> {out}, {sum(r['blob'] is not None for r in rows)} grid tags with slots -> {tags}")


if __name__ == "__main__":
    main()
