#!/usr/bin/env python3
"""The sensor bundle table: which sensor rows (clients) each activity bundle declares, per lookup group.

    python3 -I tools/packages/sensor_bundles.py <eboot.bin> <packages dir> [out dir] [reference bundles.tsv]

An activity bundle is a tag of class 0x8080076e:

    +0x0c  u32 bundle (sensor group: FNV-1 of the bundle's name; the client names its rows by it)
    +0x18  TagArray rows {u64 count, u64 offset relative to +0x20}: 16-byte {u32 type, u32, i64 name}
    +0x30  TagArray lookup groups {u64 count, u64 offset relative to +0x38}: 0x28-byte
           {i32 slice set (bubble; -1: every one), u32 phase hash, u64, u32, u32, u64 count,
            u64 offset relative to that field}: lookup tags (u32 each)

(an array's data is preceded by a 16-byte header {u64 count, u32 class, u32}). A lookup tag (class
0x808003f6) names its host definition at +0x0c; the host definition (class 0x80800861) holds a sensor
head somewhere in its data:

    +0x00 u32 bundle, +0x04 u8 type, u8, +0x06 u16 index, +0x08 i32 slice set, +0x0c u32 authority,
    +0x10 u32 hash, +0x14 u32 sense (B) schema, +0x18 u32 auth (A) schema (0xffffffff: none)

found as the first 4-aligned u32 equal to the bundle whose two schema words are each 0xffffffff or a
type id (0x8080xxxx). A head with neither schema (type 56) has no value and no client record. A lookup whose host definition names another bundle, or none (row groups: firing
areas, trigger volumes), declares no client. These are the reads D1 Reimagined's d1-worlds.mjs makes
through gibbon's definitions (s_activity_bundle, s_activity_lookup, s_sensor_host_definition),
re-derived from the tags.

Also writes <out dir>/rows.tsv: every row of every bundle (tag, bundle, index, type, name), the name being
the row's script path `<phase>.<variable>.<field>`; the mission scripts bind their variables to rows by it.

Writes <out dir>/bundles.tsv (default analysis/ps4-0133/worlds): one line per lookup group that declares
clients, in D1 Reimagined's format (tag, bundle, slice set, `type:index:AB` with A and B each 0/1), so
the backend reads either. With a reference table, reports how the two compare.
Generated output: never edit it, re-run this.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import tiger  # noqa: E402

BUNDLE_CLASS = 0x8080076E
NONE = 0xFFFFFFFF


def is_schema(v):
    return v == NONE or v >> 16 == 0x8080


def array(d, at):
    """(count, data offset) of the TagArray whose count is at `at`."""
    count, rel = struct.unpack_from("<QQ", d, at)
    return count, at + 8 + rel + 16


def sensor_head(d, bundle):
    want = struct.pack("<I", bundle)
    i = d.find(want)
    while i >= 0:
        if i % 4 == 0 and i + 0x1C <= len(d):
            b, a = struct.unpack_from("<II", d, i + 0x14)
            if is_schema(b) and is_schema(a):
                kind, _, index = struct.unpack_from("<BBH", d, i + 4)
                return kind, index, a != NONE, b != NONE
        i = d.find(want, i + 1)
    return None


def row_names(d):
    """(type, name) of each row, by index: the name is the row's script path
    (`<phase>.<variable>.<field>`, e.g. cosmo_m0_phase00_highway.obj_m0_phase00_m1._player_objective)."""
    n, at = array(d, 0x18)
    out = []
    for i in range(n):
        e = at + 16 * i
        kind, _, rel = struct.unpack_from("<IIq", d, e)
        p = e + 8 + rel
        end = d.find(b"\0", p) if 0 <= p < len(d) else -1
        out.append((kind, d[p:end].decode("utf-8", "replace") if end >= 0 else ""))
    return out


def read_bundle(P, tag):
    d = P.read(tag)
    bundle = struct.unpack_from("<I", d, 0x0C)[0]
    groups = []
    n, at = array(d, 0x30)
    for g in range(n):
        e = at + 0x28 * g
        slice_set = struct.unpack_from("<i", d, e)[0]
        count, la = array(d, e + 0x18)
        clients = []
        for k in range(count):
            lookup = struct.unpack_from("<I", d, la + 4 * k)[0]
            if not P.has(lookup):
                continue
            host = struct.unpack_from("<I", P.read(lookup), 0x0C)[0]
            if host == NONE or not P.has(host):
                continue
            head = sensor_head(P.read(host), bundle)
            # a head with neither schema (type 56 rows) carries no value: no client record
            if head and (head[2] or head[3]):
                clients.append(head)
        if clients:
            groups.append((slice_set, clients))
    # one line per slice set: lookup groups with the same slice set (one per phase) merge in order
    merged = {}
    for slice_set, clients in groups:
        merged.setdefault(slice_set, []).extend(clients)
    return bundle, list(merged.items()), row_names(d)


def bundle_tags(P):
    for pid in P.ids():
        pkg = P.package(pid)
        for i, e in enumerate(pkg.entries):
            if e.reference == BUNDLE_CLASS:
                yield tiger.file_hash(pid, i)


def line(tag, bundle, slice_set, clients):
    cs = " ".join(f"{k}:{i}:{int(a)}{int(b)}" for k, i, a, b in clients)
    return f"0x{tag:08x}\t0x{bundle:08x}\t{slice_set}\t{cs}"


def main():
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    eboot, packages = sys.argv[1], sys.argv[2]
    out = Path(sys.argv[3]) if len(sys.argv) > 3 else Path(__file__).resolve().parents[2] / "analysis/ps4-0133/worlds"
    P = tiger.Packages(packages, eboot=eboot)
    lines = []
    names = []
    tags = sorted(set(bundle_tags(P)))
    for tag in tags:
        bundle, groups, rows = read_bundle(P, tag)
        for slice_set, clients in groups:
            lines.append(line(tag, bundle, slice_set, clients))
        for i, (kind, name) in enumerate(rows):
            names.append(f"0x{tag:08x}\t0x{bundle:08x}\t{i}\t{kind}\t{name}")
    out.mkdir(parents=True, exist_ok=True)
    head = "# GENERATED by tools/packages/sensor_bundles.py. Do not edit.\n"
    (out / "bundles.tsv").write_text(head + "\n".join(lines) + "\n")
    (out / "rows.tsv").write_text(head + "bundle_tag\tgroup\tindex\ttype\tname\n" + "\n".join(names) + "\n")
    print(f"{len(tags)} bundles, {len(lines)} lookup groups with clients -> {out / 'bundles.tsv'}")
    if len(sys.argv) > 4:
        ref = {}
        for l in open(sys.argv[4]):
            if l.startswith("#") or l.startswith("bundle_tag") or not l.strip():
                continue
            f = l.rstrip("\n").split("\t")
            ref.setdefault(f[0].lower(), []).append("\t".join(f[:4]))
        ours = {}
        for l in lines:
            ours.setdefault(l.split("\t")[0], []).append(l)
        same = sum(1 for t in ref if ours.get(t) == ref[t])
        differ = [t for t in ref if t in ours and ours[t] != ref[t]]
        missing_here = [t for t in ref if t not in ours]
        only_here = [t for t in ours if t not in ref]
        print(f"reference: {len(ref)} bundles; {same} the same, {len(differ)} differ, "
              f"{len(missing_here)} only there, {len(only_here)} only here")
        for t in differ[:5]:
            print("  differ", t, "\n    ours:", ours[t], "\n    theirs:", ref[t])
        for t in missing_here[:5]:
            print("  only there", t, ref[t][:1])


if __name__ == "__main__":
    main()
