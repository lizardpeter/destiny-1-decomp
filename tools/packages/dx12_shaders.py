"""Send verified Tiger shader assets to the offline DX12 compiler."""
import argparse
import struct
import sys
from pathlib import Path

import tiger


def emit(packages, stream, selected=None):
    count = 0
    for pid in sorted(set(selected)) if selected else packages.ids():
        package = packages.package(pid)
        for index, entry in enumerate(package.entries):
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
    stream.write(struct.pack("<4I", 0, 0, count, 0))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("--package", type=lambda x: int(x, 0), action="append",
                        help="restrict shader headers to a package ID, e.g. 0x49 (repeatable)")
    args = parser.parse_args()
    emit(tiger.Packages(args.packages, args.eboot, include_startup=True), sys.stdout.buffer, args.package)
