"""Offline triangle patch linkage for 01.33. No console shader data goes to the game."""
import struct


def link(directory, stages, techniques, raster_tags):
    variants = {}
    with (directory / "patches.tsv").open("x") as links:
        links.write("technique\tvertex\thull\tdomain\tpixel\n")
        for key, (vs, hs, ds, unused, ps) in techniques:
            if unused != 0xffffffff or (ps != 0xffffffff and ps not in raster_tags):
                raise ValueError(f"{key:#x}: invalid patch shader set")
            local, hull, domain = (stages[t] for t in (vs, hs, ds))
            if (local[0], hull[0], domain[0]) != ("local", "hull", "domain"):
                raise ValueError(f"{key:#x}: incorrect patch stage")
            stride = struct.unpack_from("<I", local[1], 44)[0]
            inputs, outputs, vectors, out_stride, lanes = struct.unpack_from("<5I", hull[1], 36)
            if (inputs, outputs) != (3, 3) or stride not in (80, 96) or vectors not in (4, 11):
                raise ValueError(f"{key:#x}: unknown patch layout")
            if (out_stride, lanes) not in ((0, 1), (96, 3)):
                raise ValueError(f"{key:#x}: unknown control point output")
            layout = (stride, out_stride, vectors)
            for t in (hs, ds):
                variants[t, layout] = stages[t]
            suffix = f"{stride}-{out_stride}-{vectors}"
            links.write(f"{key:08x}\t{vs:08x}\t{hs:08x}-{suffix}\t{ds:08x}-{suffix}\t{ps:08x}\n")
    with (directory / "points").open("xb") as stream:
        n = 0
        for t, (kind, h, b) in stages.items():
            if kind == "local":
                stream.write(struct.pack("<4I", t, 11, len(h), len(b)) + h + b)
                n += 1
        stream.write(struct.pack("<4I", 0, 0, n, 0))
    with (directory / "patch_stages").open("xb") as stream:
        for (t, layout), (kind, h, b) in sorted(variants.items()):
            stream.write(struct.pack("<7I", t, 12 if kind == "hull" else 9, len(h), len(b), *layout) + h + b)
        stream.write(struct.pack("<7I", 0, 0, len(variants), 0, 0, 0, 0))


def pack(scan, points, patches, keys, output):
    shaders, records = {}, []
    pixels = dict(tuple(map(int, row.split())) for row in keys.read_text().splitlines())

    def stage(directory, name, kind):
        path = directory / name
        if path not in shaders:
            shaders[path] = (len(shaders) + 1, kind)
        return shaders[path][0]

    for line in (scan / "patches.tsv").read_text().splitlines()[1:]:
        tag, vs, hs, ds, ps = line.split()
        records.append(struct.pack("<IIIIQ", int(tag, 16), stage(points, vs + ".vs", 1),
                                   stage(patches, hs + ".hs", 3), stage(patches, ds + ".ds", 4),
                                   0 if ps == "ffffffff" else pixels[int(ps, 16)]))
    with output.open("xb") as out:
        out.write(struct.pack("<8sII", b"D1PATCH1", len(shaders), len(records)))
        for path, (key, kind) in shaders.items():
            metadata = path.with_name(path.name + ".meta").read_bytes()
            dxil = path.with_name(path.name + ".dxil").read_bytes()
            if len(metadata) < 6 or (len(metadata) - 6) % 16 or not dxil.startswith(b"DXBC"):
                raise ValueError(f"{path}: invalid patch program")
            count = (len(metadata) - 6) // 16
            out.write(struct.pack("<QI6sBBI", key, len(dxil), metadata[:6], kind, count, 0))
            out.write(metadata[6:] + dxil)
        out.writelines(records)


if __name__ == "__main__":
    import sys
    from pathlib import Path
    pack(*map(Path, sys.argv[1:]))
