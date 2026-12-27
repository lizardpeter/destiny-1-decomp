// SPDX-License-Identifier: GPL-2.0-or-later
// The level a bubble (area) shows: its static meshes with their placements, and its terrain, read from the game's
// packages for the editor's 3D view. GAME DATA: what this returns stays on this PC (the server keeps it in its cache).
import { EMPTY, floats, list } from "./pkg.mjs";
import { EXT, bubbleSets, placements } from "./static.mjs";
import { square, textureInfo, thumbnail } from "./texture.mjs";
import { Surfaces } from "./surface.mjs";

const TERRAIN = 0x80801c37;
export const TEXELS = 64;
// Which detail levels a mesh is drawn at: its category's first and last level.
export const LEVELS = [[0, 0], [0, 1], [0, 2], [0, 3], [1, 1], [1, 2], [1, 3], [2, 2], [2, 3], [3, 3], [0, 0]];

function buffer(set, tag) {
    const h = tag !== EMPTY ? set.tag(tag) : undefined, info = h && set.info(tag);
    return h && { header: h, data: set.tag(info.cls) };
}

export class Buffers {
    constructor(set) { this.set = set; this.map = new Map(); }
    vertices(tag) {
        if (!this.map.has(tag)) {
            const b = buffer(this.set, tag);
            this.map.set(tag, b?.data && { d: b.data, stride: b.header.readInt16LE(4), count: Math.floor(b.data.length / b.header.readInt16LE(4)) });
        }
        return this.map.get(tag);
    }
    indices(tag) {
        if (!this.map.has(tag)) {
            const b = buffer(this.set, tag);
            this.map.set(tag, b?.data && { d: b.data, wide: b.header[1] === 1 });
        }
        return this.map.get(tag);
    }
}

// Triangle corners of an index range; primitive 5 is a strip that restarts at the largest index.
export function triangles(ib, offset, count, primitive) {
    const size = ib.wide ? 4 : 2, end = Math.min(offset + count, Math.floor(ib.d.length / size)), at = i => (ib.wide ? ib.d.readUInt32LE(4 * i) : ib.d.readUInt16LE(2 * i));
    const out = [];
    if (primitive === 5) {
        const cut = ib.wide ? 0xffffffff : 0xffff;
        let run = 0;
        for (let i = offset; i + 2 < end; i++) {
            const a = at(i), b = at(i + 1), c = at(i + 2);
            if (c === cut) { run = 0; i += 2; continue; }
            if (a === cut || b === cut) { run = 0; continue; }
            if (a !== b && b !== c && a !== c) { if (run & 1) out.push(b, a, c); else out.push(a, b, c); }
            run++;
        }
    } else for (let i = offset; i + 2 < end; i += 3) out.push(at(i), at(i + 1), at(i + 2));
    return out;
}

// The vertices a triangle list uses, renumbered from 0: { used: [old index], index: Uint32Array }.
export function compact(tri) {
    const map = new Map(), used = [], index = new Uint32Array(tri.length);
    for (let i = 0; i < tri.length; i++) {
        let n = map.get(tri[i]);
        if (n === undefined) { n = used.length; map.set(tri[i], n); used.push(tri[i]); }
        index[i] = n;
    }
    return { used, index };
}

const s8 = v => Math.max(-127, Math.min(127, Math.round(v / 258)));

// position (4 x i16), uv (2 x i16), normal (4 x i8): 16 bytes a vertex.
export function staticVertices(v0, v1, used, model = false) {
    const out = Buffer.alloc(16 * used.length), s0 = v0.stride, s1 = v1?.stride ?? 0;
    // In a model the 12-byte vertex ends in a uv or in two bones and their weights (which add up to 255).
    const bones = model && (s0 === 0x10 || (s0 === 0xc && used.length > 0 && used.every((v, i) => i > 200 || (v + 1) * s0 > v0.d.length || v0.d[v * s0 + 10] + v0.d[v * s0 + 11] === 255)));
    const uv0 = s0 >= 12 && s0 !== 0x30 && !bones, uv1 = !uv0 && (s1 === 4 || s1 === 0xc || s1 === 0x14 || s1 === 0x18 || s1 === 0x1c);
    const n0 = s0 === 0x1c || s0 === 0x20 ? 12 : -1;
    const n1 = n0 >= 0 || !v1 ? -1 : uv1 ? (s1 === 0x18 ? 8 : s1 >= 0xc ? 4 : -1) : s1 === 0x10 || s1 === 0x14 || s1 === 8 ? 0 : -1;
    let normals = n0 >= 0 || n1 >= 0;
    used.forEach((v, i) => {
        const o = 16 * i, a = v * s0;
        if (a + s0 > v0.d.length) return;
        if (s0 === 0x30) for (let k = 0; k < 3; k++) out.writeInt16LE(Math.max(-32767, Math.min(32767, Math.round(v0.d.readFloatLE(a + 4 * k) * 32767))), o + 2 * k);
        else v0.d.copy(out, o, a, a + 6);
        if (uv0) v0.d.copy(out, o + 8, a + 8, a + 12);
        else if (uv1 && (v + 1) * s1 <= v1.d.length) v1.d.copy(out, o + 8, v * s1, v * s1 + 4);
        const [nd, at] = n0 >= 0 ? [v0.d, a + n0] : n1 >= 0 ? [v1.d, v * s1 + n1] : [];
        if (nd && at + 6 <= nd.length) for (let k = 0; k < 3; k++) out.writeInt8(s8(nd.readInt16LE(at + 2 * k)), o + 12 + k);
    });
    return { bytes: out, normals, uvs: uv0 || uv1 };
}

export function staticMaps(set, sets) {
    const out = [], seen = new Set();
    for (const s of sets) for (const p of placements(set, s)) {
        if (p.extClass !== EXT.statics) continue;
        const parent = set.tag(p.d.readUInt32LE(p.ext + 0xc)), data = parent && set.tag(parent.readUInt32LE(8)), map = data?.readUInt32LE(0x30);
        if (map === undefined || map === EMPTY || seen.has(map)) continue;
        seen.add(map);
        out.push(map);
    }
    return out;
}

// The picture a material is best known by: its first colour texture.
function colourTexture(set, material) {
    const d = set.tag(material), l = d && d.length >= 0x2c8 ? list(d, 0x2b8) : undefined;
    for (let i = 0; i < (l?.count ?? 0); i++) {
        const tag = d.readUInt32LE(l.at + 8 * i + 4), t = textureInfo(set, tag);
        if (t?.srgb && t.faces === 1 && t.depth === 1 && t.width >= 16 && [0x23, 0x24, 0x25].includes(t.format)) return tag;
    }
    return undefined;
}

// A picture whose colours are no colours: it says which paint goes where, in pure red, green and blue.
function paintMap(rgba) {
    let n = 0;
    for (let k = 0; k < rgba.length; k += 4) { const most = Math.max(rgba[k], rgba[k + 1], rgba[k + 2]); if (most > 80 && most - Math.min(rgba[k], rgba[k + 1], rgba[k + 2]) > 0.8 * most) n++; }
    return 4 * n > 0.3 * rgba.length;
}

// A surface that is blended over what is behind it: light shafts, glows and runes laid over a wall. The game draws their
// light and nothing else, so as a solid sheet they would stand in the way.
export const onlyLight = material => (material[0x20] & 0x80) !== 0;

export class Materials {
    constructor(set) { this.set = set; this.list = []; this.byTag = new Map(); this.layers = []; this.byTexture = new Map(); this.surfaces = new Surfaces(set); }
    // What a material looks like: what the game's own program for it paints, else its first colour picture.
    index(tag) {
        let i = this.byTag.get(tag);
        if (i !== undefined) return i;
        const made = this.surfaces.bake(tag, TEXELS), m = made ? { layer: this.layers.push(Buffer.from(made.rgba)) - 1, colour: made.colour } : this.#first(tag);
        i = this.list.length;
        this.list.push(m);
        this.byTag.set(tag, i);
        return i;
    }
    #first(tag) {
        const texture = colourTexture(this.set, tag), plain = { layer: -1, colour: [128, 126, 122] };
        if (texture === undefined) return plain;
        if (!this.byTexture.has(texture)) {
            const t = thumbnail(this.set, texture, TEXELS);
            let known = plain;
            if (t) {
                const rgba = square(t, TEXELS), sum = [0, 0, 0], grey = paintMap(rgba);
                for (let k = 0; k < rgba.length; k += 4) {
                    if (grey) rgba[k] = rgba[k + 1] = rgba[k + 2] = 60 + 0.4 * Math.max(rgba[k], rgba[k + 1], rgba[k + 2]);
                    rgba[k + 3] = 255;
                    sum[0] += rgba[k]; sum[1] += rgba[k + 1]; sum[2] += rgba[k + 2];
                }
                known = { layer: this.layers.push(rgba) - 1, colour: sum.map(v => Math.round((4 * v) / rgba.length)) };
            }
            this.byTexture.set(texture, known);
        }
        return { ...this.byTexture.get(texture) };
    }
}

function addStatics(set, map, out, buffers, materials, detail) {
    const d = set.tag(map), count = d.readUInt32LE(0x20), matrices = set.tag(d.readUInt32LE(0x24)), groups = new Map();
    for (const field of [0x50, 0x80]) {
        const l = list(d, field);
        for (let t = 0; t < (l?.count ?? 0); t++) {
            const tag = d.readUInt32LE(l.at + 4 * t), e = set.tag(tag);
            if (!e) continue;
            const mats = list(e, 8), meshes = list(e, 0x18), infos = list(e, 0x28);
            for (let i = 0; i < (infos?.count ?? 0); i++) {
                const at = infos.at + 0x18 * i, mesh = meshes.at + 0x18 * e.readUInt16LE(at + 8), level = LEVELS[e[mesh + 0xe]];
                if (!level) continue;
                const info = { instances: e.readUInt16LE(at), first: e.readUInt16LE(at + 0xa), material: e.readUInt32LE(mats.at + 8 * e.readUInt16LE(at + 4) + 4), level,
                    v0: e.readUInt32LE(mesh), v1: e.readUInt32LE(mesh + 4), ib: e.readUInt32LE(mesh + 8), primitive: e[mesh + 0xf], offset: e.readUInt32LE(mesh + 0x10), count: e.readUInt32LE(mesh + 0x14) };
                const key = `${field}:${info.first}:${info.instances}`;
                if (!groups.has(key)) groups.set(key, []);
                groups.get(key).push(info);
            }
        }
    }
    const meshes = new Map();
    for (const infos of groups.values()) {
        let want = detail;
        while (want > 0 && !infos.some(i => i.level[0] <= want && want <= i.level[1])) want--;
        for (const info of infos) {
            if (info.level[0] > want || want > info.level[1] || info.first + info.instances > count) continue;
            const m = set.tag(info.material);
            if (!m || m.readUInt32LE(8) !== 1 || onlyLight(m)) continue;         // the depth pass's own materials
            const key = `${info.v0}:${info.ib}:${info.offset}:${info.count}:${info.material}`;
            let mesh = meshes.get(key);
            if (!mesh) {
                const v0 = buffers.vertices(info.v0), v1 = buffers.vertices(info.v1), ib = buffers.indices(info.ib);
                if (!v0 || !ib || v0.stride < 8) continue;
                const { used, index } = compact(triangles(ib, info.offset, info.count, info.primitive));
                if (!index.length) continue;
                mesh = { ...staticVertices(v0, v1, used), index, material: materials.index(info.material), instances: [] };
                meshes.set(key, mesh);
                out.push(mesh);
            }
            const seen = (mesh.seen ??= new Set());
            for (let k = info.first; k < info.first + info.instances; k++) {
                if (seen.has(k)) continue;
                seen.add(k);
                mesh.instances.push(floats(matrices, 0x40 * k, 15));
            }
        }
    }
}

// Terrain tiles: world position = ((tile + x) / 64, (tile + y) / 64, ((tile.w + w) * 65536 + tile.z + z) / 8192).
function addTerrain(set, sets, out, buffers, materials, detail) {
    const seen = new Set();
    for (const s of sets) for (const p of placements(set, s)) {
        if (p.extClass !== TERRAIN) continue;
        const tag = p.d.readUInt32LE(p.ext + 0x18), d = set.tag(tag);
        if (!d || seen.has(tag)) continue;
        seen.add(tag);
        const move = floats(d, 0x30, 4), groups = list(d, 0x58), v0 = buffers.vertices(d.readUInt32LE(0x68)), ib = buffers.indices(d.readUInt32LE(0x70)), parts = list(d, 0x80);
        if (!v0 || !ib || !parts) continue;
        const byMaterial = new Map();
        for (let i = 0; i < parts.count; i++) {
            const at = parts.at + 0xc * i, level = LEVELS[d[at + 0xb]];
            if (!level || level[0] > detail || detail > level[1]) continue;
            const material = d.readUInt32LE(at);
            if (!byMaterial.has(material)) byMaterial.set(material, []);
            byMaterial.get(material).push(...triangles(ib, d.readUInt32LE(at + 4), d.readUInt16LE(at + 8), 5));
        }
        for (const [material, tri] of byMaterial) {
            const { used, index } = compact(tri), position = new Float32Array(3 * used.length);
            used.forEach((v, i) => {
                const a = v * v0.stride;
                if (a + 8 > v0.d.length) return;
                position[3 * i] = (move[0] + v0.d.readInt16LE(a)) / 64;
                position[3 * i + 1] = (move[1] + v0.d.readInt16LE(a + 2)) / 64;
                position[3 * i + 2] = ((move[3] + v0.d.readInt16LE(a + 6)) * 65536 + move[2] + v0.d.readInt16LE(a + 4)) / 8192;
            });
            if (index.length) out.push({ position, index, material: materials.index(material), groups: groups?.count ?? 0 });
        }
    }
}

// Everything of one bubble. detail 2 is the game's own far version (light), 0 its closest.
export function level(set, bubble, { detail = 2 } = {}) {
    const sets = bubbleSets(set, bubble), buffers = new Buffers(set), materials = new Materials(set), statics = [], terrain = [];
    for (const map of staticMaps(set, sets)) addStatics(set, map, statics, buffers, materials, detail);
    addTerrain(set, sets, terrain, buffers, materials, detail);
    return { statics, terrain, materials: materials.list, layers: materials.layers };
}
