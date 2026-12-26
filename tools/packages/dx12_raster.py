"""Build the 01.33 DX12 raster test inputs. Report every excluded stage and technique."""
import argparse
import collections
import struct
from pathlib import Path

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
    raster_tags, domains, required_domains = set(), set(), set()
    with (directory / "assets").open("xb") as stream, (directory / "unsupported.tsv").open("x") as report:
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
                    kind, tags = technique(packages, key, package.read(i))
                    counts[kind] += 1
                    if kind == "raster":
                        materials.append(struct.pack("<III", key, tags[0], tags[4]))
                    else:
                        if kind == "tessellation":
                            required_domains.add(tags[2])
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
                    counts[kind] += 1
                    report.write(f"{key:08x}\t{kind}\t{entry.reference:08x}\n")
                else:
                    shader(key, entry.subtype, header, payload)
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
    write_index(directory / "materials.d1mt", b"D1MT", materials)
    write_index(directory / "textures.d1tx", b"D1TX", images)
    print(f"{len(ids)} packages, {len(images)} textures, {dict(counts)}")
    print("Raster test only. Excluded assets are listed in unsupported.tsv.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir()
    scan(tiger.Packages(args.packages, args.eboot, include_startup=True, include_english=True), args.eboot, args.output)
