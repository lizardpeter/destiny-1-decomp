// SPDX-License-Identifier: GPL-2.0-or-later
// The model of a template, in the pose it was built in, for the editor's palette and for what stands in the level.
import { floats, list } from "./pkg.mjs";
import { Buffers, LEVELS, Materials, compact, onlyLight, staticVertices, triangles } from "./geometry.mjs";
import { entity, modelTag } from "./entity.mjs";

const MODEL = 0x80801ab5;

// A part's material: its own, or the first the entity offers for that slot.
function materialOf(d, at, part) {
    const variant = d.readInt16LE(at + 4);
    if (variant === -1 || !part?.data) return d.readUInt32LE(at);
    const p = part.d, map = list(p, part.data.at + 0x230), mats = list(p, part.data.at + 0x270);
    if (!map || !mats || variant >= map.count) return d.readUInt32LE(at);
    const first = p.readUInt32LE(map.at + 0xc * variant + 4);
    return first < mats.count ? p.readUInt32LE(mats.at + 4 * first) : d.readUInt32LE(at);
}

// Adds the model's pieces to `out` as { bytes, index, material, instances:[one placement], normals, uvs }.
export function modelPieces(set, tag, part, out, buffers, materials, detail = 1) {
    const d = set.tag(tag);
    if (!d || set.info(tag).cls !== MODEL) return 0;
    const meshes = list(d, 0x10);
    let added = 0;
    for (let m = 0; m < (meshes?.count ?? 0); m++) {
        const at = meshes.at + 0xa0 * m, scale = floats(d, at, 4), move = floats(d, at + 0x10, 4), uv = floats(d, at + 0x20, 4);
        const v0 = buffers.vertices(d.readUInt32LE(at + 0x30)), v1 = buffers.vertices(d.readUInt32LE(at + 0x34)), ib = buffers.indices(d.readUInt32LE(at + 0x40)), parts = list(d, at + 0x48);
        if (!v0 || !ib || !parts || v0.stride < 8) continue;
        const all = [];
        for (let i = 0; i < parts.count; i++) {
            const p = parts.at + 0x24 * i, level = LEVELS[d[p + 0x1f]];
            if (level) all.push({ p, level, offset: d.readUInt32LE(p + 8), count: d.readUInt32LE(p + 0xc), primitive: d.readInt16LE(p + 6), material: materialOf(d, p, part) });
        }
        let want = detail;
        while (want > 0 && !all.some(a => a.level[0] <= want && want <= a.level[1])) want--;
        const seen = new Set(), shown = all.filter(a => a.level[0] <= want && want <= a.level[1]).map(a => ({ ...a, d: set.tag(a.material) })).filter(a => a.d?.length >= 0x2c8), solid = shown.filter(a => !onlyLight(a.d));
        for (const a of solid.length ? solid : shown) {
            const key = `${a.offset}:${a.count}`;
            if (seen.has(key)) continue;        // the same corners again in another pass
            seen.add(key);
            const { used, index } = compact(triangles(ib, a.offset, a.count, a.primitive));
            if (!index.length) continue;
            // staticVertices takes the uv from whichever buffer has it: in models the second one leads with it.
            out.push({ ...staticVertices(v0, v1, used, true), index, material: materials.index(a.material),
                instances: [[scale[0], 0, 0, move[0], 0, scale[1], 0, move[1], 0, 0, scale[2], move[2], uv[0], uv[2], uv[3]]] });
            added++;
        }
    }
    return added;
}

export function modelOf(set, template, { detail = 1 } = {}) {
    const e = entity(set, template), m = e && modelTag(e);
    if (!m) return undefined;
    const buffers = new Buffers(set), materials = new Materials(set), statics = [];
    modelPieces(set, m.tag, m.part, statics, buffers, materials, detail);
    return statics.length ? { statics, terrain: [], materials: materials.list, layers: materials.layers } : undefined;
}
