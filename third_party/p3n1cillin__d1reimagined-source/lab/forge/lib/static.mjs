// SPDX-License-Identifier: GPL-2.0-or-later
// The static worlds a scenario stands in: what each of their bubbles (areas) places, as the packages say it.
//   world -> bubble -> placement set lists -> placement sets -> placements (a template, a transform and an extension)
import { EMPTY, floats, list, string } from "./pkg.mjs";

export const MANIFEST = 0x80800148;
const WORLD = 0x8080052e, PLACEMENT = 0x80800406, PLACEMENT_SIZE = 0x90;
export const EXT = { statics: 0x80801aea, spawns: 0x808003de, light: 0x80801bea, sky: 0x80801bda, decals: 0x80801a70 };

// A manifest: what its root loads. { root, cls, packages: Map(package id -> [entries]) }
export function manifest(set, tag) {
    const d = set.tag(tag);
    if (!d || d.length < 0x20) return undefined;
    const out = { tag, cls: d.readUInt32LE(0xc), root: d.readUInt32LE(0x10), packages: new Map() }, l = list(d, 0x18);
    for (let i = 0; i < (l?.count ?? 0); i++) {
        const at = l.at + 0x28 * i, entries = [], bits = list(d, at + 8), plain = list(d, at + 0x18);
        for (let k = 0; k < (plain?.count ?? 0); k++) entries.push(d.readUInt16LE(plain.at + 2 * k));
        for (let w = 0; w < (bits?.count ?? 0); w++) {
            const word = d.readUInt32LE(bits.at + 4 * w);
            for (let b = 0; word >>> b && b < 32; b++) if ((word >>> b) & 1) entries.push(32 * w + b);
        }
        out.packages.set(d.readUInt16LE(at), entries);
    }
    return out;
}

// Every static world: [{ hash, name, tag }]. Worlds are only reachable as manifest roots. A hash can stand for more
// than one (a map copied from another kept its hash), so a scenario's own destination name picks among them.
export function staticWorlds(set) {
    const out = [];
    for (const tag of set.ofClass(MANIFEST)) {
        const d = set.tag(tag);
        if (!d || d.length < 0x14 || d.readUInt32LE(0xc) !== WORLD) continue;
        const root = d.readUInt32LE(0x10), w = set.tag(root), layout = w && set.tag(w.readUInt32LE(8));
        if (layout) out.push({ hash: layout.readUInt32LE(0x10), name: string(layout, 8), tag: root });
    }
    return out;
}

export function staticWorldOf(worlds, scenario) {
    const same = worlds.filter(w => w.hash === scenario.world);
    return (same.find(w => w.name === scenario.destination) ?? same[0])?.tag;
}

const tags = (d, at) => {
    const l = list(d, at), out = [];
    for (let i = 0; i < (l?.count ?? 0); i++) out.push(d.readUInt32LE(l.at + 4 * i));
    return out;
};

export const staticBubbles = (set, world) => tags(set.tag(world), 0x10);

// The placement sets a bubble loads (its own and the shared ones), each once.
export function bubbleSets(set, bubble) {
    const out = new Set(), d = set.tag(bubble);
    if (d) for (const l of tags(d, 8)) { const ld = set.tag(l); if (ld) for (const t of tags(ld, 0x18)) out.add(t); }
    return [...out];
}

export function placement(d, at) {
    const rel = Number(d.readBigInt64LE(at + 0x88)), ext = rel ? at + 0x88 + rel : 0;
    return { at, template: d.readUInt32LE(at), rotation: floats(d, at + 0x20, 4), position: floats(d, at + 0x30, 3), scale: d.readFloatLE(at + 0x3c),
        id: d.readBigUInt64LE(at + 0x80), ext, extClass: ext ? d.readUInt32LE(ext - 4) : 0 };
}

export function placements(set, tag, at = 8) {
    const d = set.tag(tag), l = d && list(d, at), out = [];
    if (l?.cls !== PLACEMENT) return out;
    for (let i = 0; i < l.count; i++) out.push({ ...placement(d, l.at + PLACEMENT_SIZE * i), d, set: tag });
    return out;
}

// Named places a player can come in at.
export function spawnPoints(set, bubble) {
    const out = [], seen = new Set();
    for (const s of bubbleSets(set, bubble)) for (const p of placements(set, s)) {
        if (p.extClass !== EXT.spawns) continue;
        const tag = p.d.readUInt32LE(p.ext + 0xc);
        if (tag === EMPTY || seen.has(tag)) continue;
        seen.add(tag);
        const d = set.tag(tag), l = d && list(d, 8);
        for (let i = 0; i < (l?.count ?? 0); i++) {
            const at = l.at + 0x30 * i;
            out.push({ tag, index: i, name: d.readUInt32LE(at + 0x20), rotation: floats(d, at, 4), position: floats(d, at + 0x10, 3) });
        }
    }
    return out;
}
