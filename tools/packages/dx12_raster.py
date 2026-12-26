"""Build the 01.33 DX12 raster and patch shader inputs."""
import argparse
import collections
import struct
from pathlib import Path

import dx12_patches
import dx12_shaders as shaders
import dx12_textures as textures
import package_index
import tiger


def stage(packages, tag):
    if tag == 0xffffffff:
        return None
    if packages.has(tag):
        entry = packages.entry(tag)
        if entry.type == 32:
            return entry.subtype
    return -1


def technique(packages, key, data):
    if len(data) < 684:
        raise ValueError(f"{key:#x}: truncated technique")
    tags = struct.unpack_from("<I156xI156xI156xI156xI", data, 40)
    stages = tuple(stage(packages, tag) for tag in tags)
    if stages[:4] == (11, 12, 9, None) and stages[4] in (None, 8):
        return "tessellation", tags
    if stages[:4] == (9, None, None, None) and stages[4] in (None, 8):
        return "raster", tags
    # Development fallback 0180 has stale references in the retail 01.33
    # tables. Never substitute a shader for a mismatched resource.
    if tiger.split_hash(key)[0] == 0x180:
        return "unresolved", tags
    raise ValueError(f"{key:#x}: unexpected technique stages {stages}")


def base_shader(packages, tables, tag, expected):
    """0180 retained its patch-zero references when the global packages changed."""
    location = tiger.split_hash(tag)
    if not location or expected not in (8, 9):
        raise ValueError(f"{tag:#x}: invalid development shader")
    pid, index = location
    if pid not in (0x13a, 0x151, 0x154):
        raise ValueError(f"{tag:#x}: unexpected development shader package")
    if pid not in tables:
        current = packages.package(pid)
        tables[pid] = tiger.Package(current.directory, current.base, pid, [0])
    base = tables[pid]
    if base.patch_id != 0 or index >= len(base.entries):
        raise ValueError(f"{tag:#x}: missing base shader")
    entry = base.entries[index]
    src = tiger.split_hash(entry.reference)
    if (entry.type, entry.subtype) != (32, expected) or not src or src[0] != pid or src[1] >= len(base.entries):
        raise ValueError(f"{tag:#x}: invalid base shader reference")
    body = base.entries[src[1]]
    if (body.type, body.subtype) != (1, expected):
        raise ValueError(f"{tag:#x}: invalid base shader payload")
    header, payload = base.read(index), base.read(src[1])
    if len(header) < 60 or not payload or (expected == 9 and struct.unpack_from("<I", header, 16)[0]):
        raise ValueError(f"{tag:#x}: invalid base shader stage")
    current_stage = stage(packages, tag)
    if current_stage in (8, 9, 11, 12):
        if (current_stage != expected or packages.read(tag) != header or
                packages.read(packages.entry(tag).reference) != payload):
            raise ValueError(f"{tag:#x}: shader collision between patch zero and current patch")
        return None
    return tag, expected, header, payload


def write_index(path, magic, rows):
    with path.open("xb") as stream:
        stream.write(struct.pack("<4sII", magic, 1, len(rows)))
        stream.writelines(rows)


def scan(packages, eboot, directory):
    expected = package_index.read_packages()
    ids = packages.ids()
    if sorted(pid for pid, lang in expected) != ids:
        raise ValueError("expected all English and neutral 01.33 packages including startup")
    counts = collections.Counter()
    materials, images = [], []
    historical = {}
    stages, patches = {}, []
    raster_tags, domains, required_domains = set(), set(), set()
    with (directory / "assets").open("xb") as stream, (directory / "patch-stages.tsv").open("x") as report:
        report.write("tag\tkind\treferences\n")

        def shader(key, kind, header, payload):
            stream.write(struct.pack("<4I", key, kind, len(header), len(payload)))
            stream.write(header)
            stream.write(payload)
            raster_tags.add(key)
            counts["shaders"] += 1

        for pid in ids:
            package = packages.package(pid)
            name, entries, named = expected[pid, packages.language(pid)]
            if (package.path(package.patch_id).name, len(package.entries), len(package.named)) != (name, entries, named):
                raise ValueError(f"wrong patch or tables for {name}")
            for i, entry in enumerate(package.entries):
                key = tiger.file_hash(pid, i)
                if (entry.type, entry.subtype, entry.reference) == (16, 0, 0x80801ad7):
                    data = package.read(i)
                    kind, tags = technique(packages, key, data)
                    if (kind == "tessellation") != ((data[8] & 0xfe) == 4):
                        raise ValueError(f"{key:#x}: inconsistent mesh patch flag")
                    if kind == "unresolved":
                        if tags[1:4] != (0xffffffff,) * 3:
                            raise ValueError(f"{key:#x}: unexpected development stages")
                        for tag, expected_stage in ((tags[0], 9), (tags[4], 8)):
                            if historical.setdefault(tag, expected_stage) != expected_stage:
                                raise ValueError(f"{tag:#x}: conflicting shader stages")
                        counts["patch_zero_pairs"] += 1
                        kind = "raster"
                    counts[kind] += 1
                    if kind == "raster":
                        materials.append(struct.pack("<III", key, tags[0], tags[4]))
                    else:
                        if kind == "tessellation":
                            required_domains.add(tags[2])
                            patches.append((key, tags))
                        report.write(f"{key:08x}\t{kind}\t" + " ".join(f"{t:08x}" for t in tags) + "\n")
                if entry.type != 32:
                    continue
                if entry.subtype in (1, 2, 3):
                    record = textures.record(key, package.read(i))
                    if record is None:
                        raise ValueError(f"{key:#x}: unsupported texture")
                    images.append(record)
                if entry.subtype not in (8, 9, 11, 12):
                    continue
                if not packages.has(entry.reference) or packages.entry(entry.reference).type != 1:
                    raise ValueError(f"{key:#x}: missing shader payload")
                header, payload = package.read(i), packages.read(entry.reference)
                if not header or not payload:
                    raise ValueError(f"{key:#x}: empty shader")
                kind = {11: "local", 12: "hull"}.get(entry.subtype)
                if entry.subtype == 9 and struct.unpack_from("<I", header, 16)[0] == 2:
                    kind = "domain"
                if kind == "domain":
                    domains.add(key)
                if kind:
                    stages[key] = kind, header, payload
                    counts[kind] += 1
                    report.write(f"{key:08x}\t{kind}\t{entry.reference:08x}\n")
                else:
                    shader(key, entry.subtype, header, payload)
            packages.release_all()
        tables = {}
        try:
            for tag, expected_stage in sorted(historical.items()):
                row = base_shader(packages, tables, tag, expected_stage)
                if row:
                    shader(*row)
                    counts["patch_zero_shaders"] += 1
        finally:
            for base in tables.values():
                base.close()
            packages.release_all()
        if domains & raster_tags or not required_domains.issubset(domains):
            raise ValueError("domain shader cannot be compiled as a vertex shader")
        for record in materials:
            key, vs, ps = struct.unpack("<III", record)
            if vs not in raster_tags or (ps != 0xffffffff and ps not in raster_tags):
                raise ValueError(f"{key:#x}: incomplete raster technique")
        for row in shaders.builtins(eboot):
            shader(*row)
        stream.write(struct.pack("<4I", 0, 0, counts["shaders"], 0))
    dx12_patches.link(directory, stages, patches, raster_tags)
    write_index(directory / "materials.d1mt", b"D1MT", materials)
    write_index(directory / "textures.d1tx", b"D1TX", images)
    print(f"{len(ids)} packages, {len(images)} textures, {dict(counts)}")
    print("Patch shader inputs are listed in patch-stages.tsv.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir()
    scan(tiger.Packages(args.packages, args.eboot, include_startup=True, include_english=True), args.eboot, args.output)
