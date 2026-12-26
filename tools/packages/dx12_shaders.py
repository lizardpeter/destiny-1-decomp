"""Send verified Tiger shader assets to the offline DX12 compiler."""
import argparse
import struct
import sys
from pathlib import Path

import tiger


def material_record(packages, key, data):
    # 01.33 technique tag 0x80801ad7. Stage hashes at offsets 40 and 680.
    if len(data) < 684:
        raise ValueError(f"{key:#x}: truncated technique")
    vertex, pixel = struct.unpack_from("<I636xI", data, 40)
    for ref, stage in ((vertex, 9), (pixel, 8)):
        if stage == 8 and ref == 0xffffffff:
            continue
        if not packages.has(ref) or (packages.entry(ref).type, packages.entry(ref).subtype) != (32, stage):
            raise ValueError(f"{key:#x}: invalid shader reference {ref:#x}")
    return struct.pack("<III", key, vertex, pixel)


def emit(packages, stream, selected=None, materials=None):
    records = []
    count = 0
    for pid in sorted(set(selected)) if selected else packages.ids():
        package = packages.package(pid)
        for index, entry in enumerate(package.entries):
            if materials and entry.type == 16 and entry.subtype == 0 and entry.reference == 0x80801ad7:
                records.append(material_record(packages, tiger.file_hash(pid, index), package.read(index)))
            if entry.type != 32 or entry.subtype not in (8, 9):
                continue
            key = tiger.file_hash(pid, index)
            if not packages.has(entry.reference) or packages.entry(entry.reference).type != 1:
                raise ValueError(f"{key:#x}: missing shader payload {entry.reference:#x}")
            header, payload = package.read(index), packages.read(entry.reference)
            stream.write(struct.pack("<4I", key, entry.subtype, len(header), len(payload)))
            stream.write(header)
            stream.write(payload)
            count += 1
        # Payloads may come from other packages. Keep memory bounded during large scans.
        packages.release_all()
    if not count:
        raise ValueError("no shader assets")
    if materials:
        with materials.open("xb") as out:
            out.write(struct.pack("<4sII", b"D1MT", 1, len(records)))
            out.writelines(records)
    stream.write(struct.pack("<4I", 0, 0, count, 0))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("--package", type=lambda x: int(x, 0), action="append",
                        help="restrict shader headers to a package ID, e.g. 0x49 (repeatable)")
    parser.add_argument("--materials", type=Path, help="write 01.33 material shader references")
    args = parser.parse_args()
    emit(tiger.Packages(args.packages, args.eboot, include_startup=True), sys.stdout.buffer, args.package, args.materials)
