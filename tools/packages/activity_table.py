#!/usr/bin/env python3
"""The activity table: every activity definition of the client with the scenario it loads.

    python3 -I tools/packages/activity_table.py <eboot.bin> <packages dir | URL prefix> [out dir]

The definitions come from the activity table (investment root +0x48, tag 80a63a73, already extracted by
investment_definitions.py): a TagArray at +0x08 of 16-byte rows {u32 activity hash, u32, i64 relative -> the
0x100-byte definition}. A definition holds at +0x58 a relative string, the scenario name; +0x88 a type tag;
+0xa4 the activity type (FNV-1 of its name: 648999f4 = "story", Bungie's ACTIVITY_TYPE_STORY). The client loads a scenario by that name through the packages' named-tag
tables (package_index.py, analysis/ps4-0133/packages/named.tsv): the plain tag of class 0x808008ba with that
name, whose +0x40 is the file hash of its `:scenario_client` tag (+0x0c the private instance checksum, +0x10 the public one, +0x48 the bubble TagArray). The named entry
`<name>:scenario_client` itself can name an entry of another package generation, so the child link is followed.

Writes, under out dir (default analysis/ps4-0133/activities):

    index.tsv       each plain and scenario client tag read: hash, entry reference, size, sha256, package file
    tags/<hash>.bin those tags, as stored
    activities.tsv  one row per activity definition (index = the client's activity index)

activities.tsv is a function of the committed activity table tag, the package index and tags/ (table() below), so
CI regenerates it offline; the tags are checked against the packages over HTTP range requests (a URL prefix is
read that way here too: only the blocks holding these tags are fetched). A name with
no plain tag in the current packages ("does not exist": the client cannot load it) has no scenario columns.
Generated output: never edit it, re-run this.
"""
import hashlib
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package_index  # noqa: E402
import tiger  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
INVESTMENT = ROOT / "analysis" / "ps4-0133" / "investment"
OUT = ROOT / "analysis" / "ps4-0133" / "activities"
ACTIVITY_TABLE = 0x80A63A73
PLAIN_CLASS = 0x808008BA
COLUMNS = ["index", "hash", "type_tag", "activity_type", "name", "plain_tag", "scenario_tag", "checksum",
           "checksum_public", "bubbles", "absent_bubbles", "start_region", "public_regions", "capture_start"]
# Where Bungie's activity host started each activity, as D1 Reimagined read it from its private captures of the
# live servers (third_party snapshot; see docs/related-projects.md). Only rows whose source is a capture are taken.
CAPTURES = ROOT / "third_party" / "p3n1cillin__d1reimagined-source" / "ps4" / "fixtures" / "56578" / "worlds" / "activities.tsv"
SLICE_SET = 0x3C   # a bubble's slice-set entry: +0 valid, +4 name hash (FNV-1), +0x30 bubble hash, +0x34 its tag


def definitions(table):
    """(activity hash, type tag, activity type hash, scenario name or None) of each row of the activity table."""
    count, offset = struct.unpack_from("<qq", table, 8)
    base = 8 + 8 + offset + 0x10
    out = []
    for i in range(count):
        h, _, rel = struct.unpack_from("<IIq", table, base + 16 * i)
        d = base + 16 * i + 8 + rel
        s, = struct.unpack_from("<q", table, d + 0x58)
        name = table[d + 0x58 + s:].split(b"\0", 1)[0].decode("ascii") if s else None
        type_tag, = struct.unpack_from("<I", table, d + 0x88)
        mm, = struct.unpack_from("<I", table, d + 0xA4)
        out.append((h, type_tag, mm, name))
    return out


def scenario(plain, client):
    """(scenario client hash, checksum, public checksum, bubbles) from the plain tag and its scenario client."""
    child, = struct.unpack_from("<I", plain, 0x40)
    checksum, public = struct.unpack_from("<II", client, 0x0C)
    bubbles, = struct.unpack_from("<q", client, 0x48)
    return child, checksum, public, bubbles


def start_region(client):
    """The region a private instance of this scenario starts in, or None: the slice set named after the scenario's
    first phase (region = bubble * 8 + slice set, the client's slice-set slot). Scenario client tag: +0x48 bubbles
    {count, rel} -> 0x18-byte {u32 name hash, i64 count, i64 rel} -> SLICE_SET-byte slice sets; +0x58 phases
    {count, rel} -> 8-byte {u32 name hash, u32}. The prologue's first phase, cosmo_m0_phase00_highway_intro, names
    the highway bubble's slice set 1 (region 113): there the activity host plays the resurrection cinematic, which
    places the player (that set has no spawn points of its own). Every one of the 24 activities with both this and
    a live capture start (capture_start) agrees; the test checks it."""
    def array(at):
        count, rel = struct.unpack_from("<qq", client, at)
        return count, at + 8 + rel + 0x10
    phases, at = array(0x58)
    if not phases:
        return None
    first, = struct.unpack_from("<I", client, at)
    bubbles, at = array(0x48)
    for b in range(bubbles):
        sets, sat = array(at + 0x18 * b + 8)
        for s in range(sets):
            if struct.unpack_from("<I", client, sat + SLICE_SET * s + 4)[0] == first:
                return b * 8 + s
    return None


def absent_bubbles(client):
    """The bubbles of the world this scenario has no first slice set for: none at all, or one that is not valid (+0).
    The activity host must name none (-1) for them: the client checks that byte of the set it is given and fails the
    load if it is 0 ("activity client bubble state index was valid, but state itself was invalid"), and for a bubble
    with no sets it reads whatever lies there."""
    def array(at):
        count, rel = struct.unpack_from("<qq", client, at)
        return count, at + 8 + rel + 0x10
    out = []
    bubbles, at = array(0x48)
    for b in range(bubbles):
        sets, sat = array(at + 0x18 * b + 8)
        if not sets or not client[sat]:
            out.append(b)
    return out


def public_regions(client):
    """The scenario's public slice sets as regions: a slice-set entry's u32 at +0x0c is 1 (the client logs such a
    set as PUBnn.nn, a private one as PRVnn.nn; in patrol_deltas_com01 they are 0, 48, 56, 88, 96 and 160)."""
    def array(at):
        count, rel = struct.unpack_from("<qq", client, at)
        return count, at + 8 + rel + 0x10
    out = []
    bubbles, at = array(0x48)
    for b in range(bubbles):
        sets, sat = array(at + 0x18 * b + 8)
        out += [b * 8 + s for s in range(sets) if struct.unpack_from("<I", client, sat + SLICE_SET * s + 0x0C)[0] == 1]
    return out


def capture_starts(path=CAPTURES):
    """activity index -> start region, for the rows a live capture stands behind (start_source "capture...")."""
    lines = [l.split("\t") for l in Path(path).read_text().splitlines() if not l.startswith("#")]
    head = lines[0]
    rows = [dict(zip(head, l)) for l in lines[1:]]
    return {int(r["index"]): int(r["start_region"]) for r in rows if r["start_source"].startswith("capture")}


def table(activity_table, plain_by_name, read, captures=None):
    """The rows of activities.tsv; plain_by_name: scenario name -> plain tag hash; read(hash) -> tag bytes;
    captures: activity index -> live start region (capture_starts())."""
    captures = capture_starts() if captures is None else captures
    rows = []
    for index, (h, type_tag, mm, name) in enumerate(definitions(activity_table)):
        row = {"index": index, "hash": f"{h:08x}", "type_tag": f"{type_tag:08x}", "activity_type": f"{mm:08x}",
               "name": name or "-", "plain_tag": "-", "scenario_tag": "-", "checksum": "-", "checksum_public": "-",
               "bubbles": "-", "absent_bubbles": "-", "start_region": "-", "public_regions": "-", "capture_start": "-"}
        plain = plain_by_name.get(name)
        if plain is not None:
            tag = read(plain)
            client = read(struct.unpack_from("<I", tag, 0x40)[0])
            child, checksum, public, bubbles = scenario(tag, client)
            start = start_region(client)
            row.update(public_regions=",".join(map(str, public_regions(client))) or "-",
                       absent_bubbles=",".join(map(str, absent_bubbles(client))) or "-",
                       capture_start=captures.get(index, "-"))
            row.update(plain_tag=f"{plain:08x}", scenario_tag=f"{child:08x}", checksum=f"{checksum:08x}",
                       checksum_public=f"{public:08x}", bubbles=bubbles, start_region="-" if start is None else start)
        rows.append(row)
    return rows


def write_table(rows, out):
    lines = ["# GENERATED by tools/packages/activity_table.py. Do not edit.", "\t".join(COLUMNS)]
    lines += ["\t".join(str(r[c]) for c in COLUMNS) for r in rows]
    Path(out).write_text("\n".join(lines) + "\n")


def read_index(path):
    """index.tsv -> {hash: (reference, size, sha256, package file)}."""
    rows = {}
    for line in Path(path).read_text().splitlines()[2:]:
        h, ref, size, sha, package = line.split("\t")
        rows[int(h, 16)] = (int(ref, 16), int(size), sha, package)
    return rows


def plain_tags(named, names):
    """Scenario name -> plain tag hash for each of names, from package_index.py's named.tsv rows (language-neutral
    packages). A scenario name with two plain tags is refused: which one the client loads is not known."""
    out = {}
    for h, cls, name, _pid, lang in named:
        if cls == PLAIN_CLASS and lang is None and name in names:
            if name in out and out[name] != h:
                raise ValueError(f"{name}: more than one plain tag")
            out[name] = h
    return out


def scenario_names(table):
    return {n for *_, n in definitions(table) if n}


def committed(out=OUT):
    """activities.tsv rows from the committed activity table tag, the package index and tags/."""
    t = (INVESTMENT / "tags" / f"{ACTIVITY_TABLE:08x}.bin").read_bytes()
    plain = plain_tags(package_index.read_named(), scenario_names(t))
    return table(t, plain, lambda h: (out / "tags" / f"{h:08x}.bin").read_bytes())


def extract(pkgs, out=OUT):
    """Read each activity's plain tag and scenario client tag from the packages; write index.tsv and tags/."""
    t = (INVESTMENT / "tags" / f"{ACTIVITY_TABLE:08x}.bin").read_bytes()
    plain = plain_tags(package_index.read_named(), scenario_names(t))
    tags = {}
    for name in sorted(plain):
        h = plain[name]
        tags[h] = pkgs.read(h)
        child, = struct.unpack_from("<I", tags[h], 0x40)
        tags[child] = pkgs.read(child)
    (out / "tags").mkdir(parents=True, exist_ok=True)
    for old in (out / "tags").glob("*.bin"):
        old.unlink()
    lines = ["# GENERATED by tools/packages/activity_table.py. Do not edit.", "hash\treference\tsize\tsha256\tpackage"]
    for h in sorted(tags):
        (out / "tags" / f"{h:08x}.bin").write_bytes(tags[h])
        p = pkgs.package(tiger.split_hash(h)[0])
        lines.append(f"{h:08x}\t{pkgs.entry(h).reference:08x}\t{len(tags[h])}\t{hashlib.sha256(tags[h]).hexdigest()}\t"
                     f"{p.base}_{p.id:04x}_{p.patches[-1]}.pkg")
    (out / "index.tsv").write_text("\n".join(lines) + "\n")
    return len(tags)


def packages(source, eboot):
    """The language-neutral packages of package_index.py's packages.tsv, in a directory or at a URL prefix."""
    files = [f for (_, lang), (f, *_r) in package_index.read_packages().items() if lang is None]
    if source.startswith(("http://", "https://")):
        return tiger.Packages.remote(source, files, eboot)
    return tiger.Packages(source, eboot)


def main():
    eboot, source = sys.argv[1], sys.argv[2]
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else OUT
    k = extract(packages(source, eboot), out)
    rows = committed(out)
    write_table(rows, out / "activities.tsv")
    print(f"{len(rows)} activities, {sum(r['scenario_tag'] != '-' for r in rows)} with a scenario, {k} tags -> {out}")


if __name__ == "__main__":
    main()
