"""Build immutable D1TX layout metadata from local v24 package texture headers."""
import argparse
import struct
from pathlib import Path

import oodle
import tiger


def record(key, data):
    if len(data) < 0x36:
        raise ValueError(f"short texture header {key:#x}")
    _, fmt, size, layout, extent, layers = struct.unpack_from("<6I", data)
    # The 2D backend represents 1D lookup tables with a single row.
    volume = layout >> 28 == 10
    cube = layout >> 28 == 11
    depth = (extent & 8191) + 1
    if layout >> 28 not in (8, 9, 10, 11) or (layout >> 12) & 15 or (not volume and depth != 1):
        return None
    if layers & 0x3ffffff != (5 << 13 if cube else 0):
        return None  # base-level, non-array views
    code = (fmt >> 20) & 63
    kind = (fmt >> 26) & 15
    selectors = layout & 4095
    types = {1: (0, 1), 2: (0, 1, 7), 3: (0, 1), 4: (7,), 5: (0, 1, 7),
             10: (0, 1, 9), 12: (0, 1, 7), 14: (7,), 35: (0, 9), 36: (0, 9),
             37: (0, 9), 38: (0, 1), 39: (0, 1), 40: (0, 1, 7), 41: (0, 9)}
    if kind not in types.get(code, ()) or any((selectors >> shift) & 7 in (2, 3) for shift in range(0, 12, 3)):
        return None
    native = code | (kind << 8) | (selectors << 12)
    width, height = (size & 16383) + 1, ((size >> 14) & 16383) + 1
    if layout >> 28 == 8 and height != 1:
        return None
    initial = (native, width, height, ((layout >> 16) & 15) + 1)
    full = (native, *struct.unpack_from("<HH", data, 0x28), data[0x31])
    flags = (layout >> 25) & 1
    if data[0x34] and full[3] > 1:
        flags |= 2 | (4 if data[0x35] else 0)
    else:
        full = initial
    if cube:
        if width != height or full[1] != full[2]:
            return None
        flags |= 8
    if volume:
        if flags & 2 or (code >= 35 and (code, kind) != (39, 0)) or max(width, height, depth) > 2048:
            return None
        flags |= depth << 8
    return struct.pack("<12I", key, *initial, *full, (layout >> 20) & 31, ((extent >> 13) & 16383) + 1, flags)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("packages", type=Path)
    parser.add_argument("eboot", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    oodle.init(args.eboot)
    source = tiger.Packages(args.packages, include_startup=True, include_english=True)
    rows = []
    skipped = 0
    for pid in source.ids():
        package = source.package(pid)
        for index, entry in enumerate(package.entries):
            if entry.type == 32 and entry.subtype in (1, 2, 3):
                item = record(tiger.file_hash(pid, index), package.read(index))
                if item is None:
                    skipped += 1
                else:
                    rows.append(item)
        source.release(pid)
    if not rows:
        raise SystemExit("no supported texture headers")
    with args.output.open("xb") as out:
        out.write(struct.pack("<4sII", b"D1TX", 1, len(rows)))
        out.writelines(rows)
    print(f"{len(rows)} textures indexed, {skipped} unsupported layouts skipped")


if __name__ == "__main__":
    main()
