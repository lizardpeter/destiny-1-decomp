#!/usr/bin/env python3
"""The client's item table: every inventory item definition, in the order the client indexes them.

    python3 -I tools/packages/item_table.py <eboot.bin> <packages dir> [out.tsv]

The client names an item by its index in the inventory item map (investment root +0x288, tag 80a5ffbe in
analysis/ps4-0133/investment/tags/; definitions manager vtable +0x410 resolves an index to its definition). Each
map row is 0x18 bytes {u32 item hash, 12 bytes, u32 definition tag handle, 4 bytes}. This reads every definition
tag (class 0x80801806) the map names from the packages and writes, per index (default
analysis/ps4-0133/investment/items.tsv; docs/investment.md, "Item definitions"):

    index hash definition   the map row
    slot level tier         definition +0x88, +0x89, +0x8a (u8): item slot code, required level, tier
    equipment_row exclusive the equip block (relative offset at +0x18; read by the can-equip check 00269a50):
                            +0x18 i8 equipment slot row (-1: not equippable), +0x14 i32 exclusive group (0 none)
    required_flags          the equip block's +0x00 list of requirement lists, each element {u32, u32 unlock flag}:
                            the flags, comma-separated in order
    requirements            the same lists as unlock expressions (0028ea60 wants every one to hold, each through
                            0028e590): expressions separated by ";", instructions by ",", each opcode:operand
    class                   titan, hunter or warlock when a required flag is one of that class's (CLASS_FLAGS)
    stats                   relative offset at +0x50 (read by 0026fa00): {u8 stat, 3 bytes, i32 value} as stat:value
    pattern base gear       the arrangement (relative offset at +0x60): +0x60 i16 weapon sandbox pattern (-1 none), +0x00 list
                            of {i8 key, u8, i16 gear} whose key -1 row is the base gear, +0x20 the same for the
                            gear parts (key:gear)

    talent_grid             the i16 at the start of the block behind the relative offset at +0x58: the item's talent
                            grid, a row of talent_grids.tsv (-1 none). An instance carries it at instance data
                            +0x20 (00283da0); the 40 items of the saved Bungie.net account name the same row
                            by their talentGridHash (the backend's import test)
    unique                  definition +0x8b (u8): 1 when every unit is an instance of its own (the inventory list
                            removes such an entry by its instance id, 01017320; the stack counter compares instance
                            ids, 0026be90), 0 when units stack in one entry's quantity
    max_stack               definition +0x84 (i32): the most units one stack holds (Bungie's maxStackSize for every
                            one of the 577 items that stack more than one)

A list is a TagArray {i64 count, i64 offset}: its data starts offset + 0x18 bytes after the TagArray. A relative
offset of 0 means the block is absent (written as empty cells). Generated output: never edit it, re-run this.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

ROOT = Path(__file__).resolve().parents[2]
INVESTMENT = ROOT / "analysis" / "ps4-0133" / "investment"
ITEM_MAP = 0x80a5ffbe
DEFINITION_CLASS = 0x80801806
# The class-limited unlock flags an item's equip requirements name (research notes of the earlier repo; the test
# checks every class this gives against the class Bungie's manifest gives the same item hash).
CLASS_FLAGS = {"hunter": range(2488, 2494), "titan": range(2510, 2516), "warlock": range(2517, 2523)}
COLUMNS = ["index", "hash", "definition", "slot", "level", "tier", "equipment_row", "exclusive", "required_flags",
           "class", "stats", "pattern", "base", "gear", "talent_grid", "requirements",
           "unique", "max_stack"]


def tag_array(data, at):
    """(count, data offset) of the TagArray at `at`."""
    count, offset = struct.unpack_from("<qq", data, at)
    return count, at + 8 + offset + 0x10


def relative(data, at):
    """The block a relative offset at `at` points to, or None when it is 0."""
    rel, = struct.unpack_from("<q", data, at)
    return at + rel if rel else None


def item_map(data):
    """[(hash, definition handle)] in index order."""
    count, start = tag_array(data, 8)
    return [(struct.unpack_from("<I", data, start + 0x18 * i)[0], struct.unpack_from("<I", data, start + 0x18 * i + 16)[0])
            for i in range(count)]


def expression(data, at):
    """The unlock expression in the TagArray at `at`: [(i8 opcode, i32 operand)] (8-byte instructions, operand at +4)."""
    n, start = tag_array(data, at)
    return [struct.unpack_from("<b3xi", data, start + 8 * k) for k in range(n)]


def definition(data):
    """The columns of one item definition tag (as a dict, cells as strings)."""
    slot, level, tier = data[0x88], data[0x89], data[0x8a]
    row = {"slot": slot, "level": level, "tier": tier, "equipment_row": "", "exclusive": "", "required_flags": "",
           "class": "", "stats": "", "pattern": "", "base": "", "gear": "", "talent_grid": "", "requirements": "",
           "unique": data[0x8b], "max_stack": struct.unpack_from("<i", data, 0x84)[0]}
    equip = relative(data, 0x18)
    if equip is not None:
        row["equipment_row"] = struct.unpack_from("<b", data, equip + 0x18)[0]
        row["exclusive"] = struct.unpack_from("<i", data, equip + 0x14)[0]
        flags = []
        groups, at = tag_array(data, equip)
        for g in range(groups):
            n, inner = tag_array(data, at + 16 * g)
            flags += [struct.unpack_from("<I", data, inner + 8 * k + 4)[0] for k in range(n)]
        row["required_flags"] = ",".join(map(str, flags))
        row["requirements"] = ";".join(
            ",".join(f"{op}:{operand}" for op, operand in expression(data, at + 16 * g)) for g in range(groups))
        classes = {c for c, r in CLASS_FLAGS.items() for f in flags if f in r}
        if len(classes) > 1:
            raise ValueError(f"item requires flags of several classes: {sorted(classes)}")
        row["class"] = next(iter(classes), "")
    stats = relative(data, 0x50)
    if stats is not None:
        n, at = tag_array(data, stats)
        row["stats"] = ",".join(f"{data[at + 8 * k]}:{struct.unpack_from('<i', data, at + 8 * k + 4)[0]}"
                                for k in range(n))
    grid = relative(data, 0x58)
    if grid is not None:
        row["talent_grid"] = struct.unpack_from("<h", data, grid)[0]
    arrangement = relative(data, 0x60)
    if arrangement is not None:
        row["pattern"] = struct.unpack_from("<h", data, arrangement + 0x60)[0]

        def parts(at):
            n, start = tag_array(data, at)
            return [(struct.unpack_from("<b", data, start + 4 * k)[0], struct.unpack_from("<h", data, start + 4 * k + 2)[0])
                    for k in range(n)]
        base = [g for k, g in parts(arrangement) if k == -1]
        row["base"] = base[0] if base else ""
        row["gear"] = ",".join(f"{k}:{g}" for k, g in parts(arrangement + 0x20))
    return row


def table(item_map_data, read):
    """The rows of items.tsv; read(handle) -> (class, definition tag bytes)."""
    rows = []
    for index, (h, d) in enumerate(item_map(item_map_data)):
        cls, blob = read(d)
        if cls != DEFINITION_CLASS:
            raise ValueError(f"item {index}: definition {d:08x} has class {cls:08x}")
        if struct.unpack_from("<I", blob, 0x78)[0] != h:
            raise ValueError(f"item {index}: definition {d:08x} names another hash")
        rows.append({"index": index, "hash": h, "definition": f"{d:08x}", **definition(blob)})
    return rows


def write(rows, out):
    lines = ["# GENERATED by tools/packages/item_table.py. Do not edit.", "\t".join(COLUMNS)]
    lines += ["\t".join(str(r[c]) for c in COLUMNS) for r in rows]
    Path(out).write_text("\n".join(lines) + "\n")


def main():
    import tiger
    eboot, packages = sys.argv[1], sys.argv[2]
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else INVESTMENT / "items.tsv"
    pkgs = tiger.Packages(packages, eboot)
    rows = table(pkgs.read(ITEM_MAP), lambda h: (pkgs.entry(h).reference, pkgs.read(h)))
    write(rows, out)
    print(f"{len(rows)} items -> {out}")


if __name__ == "__main__":
    main()
