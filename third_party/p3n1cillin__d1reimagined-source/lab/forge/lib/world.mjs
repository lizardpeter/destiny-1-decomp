// SPDX-License-Identifier: GPL-2.0-or-later
// A world as the game's own packages describe it: its areas (slice sets), the bundles each one loads and
// every row of those bundles with what its host definition says.
import { EMPTY, NO_NAME, fnv1, floats, hex, list, pointer, rowRef, string } from "./pkg.mjs";

const SUFFIX = ":scenario_client";
export const ROW = { squad: 1, actor: 2, objective: 3, object: 4, sequence: 5, cinematic: 6, timer: 17, monitor: 28, trigger: 29,
    playerObjective: 32, filter: 33, firingArea: 41, firingAreaSet: 42, pointSet: 45, path: 56, volume: 58, navPoint: 60 };

export function worldTags(set) {
    const out = new Map();
    for (const id of set.ids()) for (const t of set.package(id).namedTags())
        if (t.name.endsWith(SUFFIX)) out.set(t.name.slice(0, -SUFFIX.length), t.tag);
    return out;
}

export function scenario(set, tag) {
    const d = set.tag(tag), bubbles = list(d, 0x48), out = { destination: string(d, 0x30), world: d.readUInt32LE(0x38), slices: [] };
    for (let b = 0; b < (bubbles?.count ?? 0); b++) {
        const states = list(d, bubbles.at + 0x18 * b + 8);
        for (let s = 0; s < (states?.count ?? 0); s++) {
            const at = states.at + 0x3c * s, descriptor = d.readUInt32LE(at + 0x34);
            const slice = { slice: 8 * b + s, bubble: b, state: s, valid: d[at] !== 0, stateHash: d.readUInt32LE(at + 4), public: d[at + 0xc] !== 0,
                region: d.readUInt32LE(at + 0x30), descriptor, global: [], authoritative: [], private: [] };
            const sd = set.tag(descriptor);
            if (sd) {
                slice.world = sd.readUInt32LE(0x10); slice.staticBubble = sd.readUInt32LE(0x18); slice.blueprint = sd.readUInt32LE(0x1c);
                const bs = set.tag(slice.blueprint);
                if (bs) [["global", 8], ["authoritative", 0x18], ["private", 0x28]].forEach(([k, f]) => {
                    const l = list(bs, f);
                    for (let i = 0; i < (l?.count ?? 0); i++) slice[k].push(bs.readUInt32LE(l.at + 4 * i));
                });
            }
            out.slices.push(slice);
        }
    }
    return out;
}

export function bundle(set, tag) {
    const d = set.tag(tag);
    if (!d) return undefined;
    const out = { tag, bundle: d.readUInt32LE(0xc), world: d.readUInt32LE(8), slotted: d.readUInt16LE(0x10), rows: [], groups: [] };
    const rows = list(d, 0x18), groups = list(d, 0x30);
    for (let i = 0; i < (rows?.count ?? 0); i++) out.rows.push({ type: d[rows.at + 16 * i], index: i, name: string(d, rows.at + 16 * i + 8) });
    for (let i = 0; i < (groups?.count ?? 0); i++) {
        const at = groups.at + 0x28 * i, l = list(d, at + 0x18), g = { slice: d.readInt32LE(at), phase: d.readUInt32LE(at + 4), placement: d.readUInt32LE(at + 0x10), lookups: [] };
        for (let k = 0; k < (l?.count ?? 0); k++) g.lookups.push(d.readUInt32LE(l.at + 4 * k));
        out.groups.push(g);
    }
    return out;
}

// A row's host: { tag, at (its definition), cls, sensor:{bundle,type,index}, slice, authority, ident, sense, auth, name }.
export function hostAt(d) {
    if (!d || d.length < 0x60) return undefined;
    const at = 0x18 + Number(d.readBigInt64LE(0x18)), instance = 0x10 + Number(d.readBigInt64LE(0x10));
    if (at < 4 || at + 0x68 > d.length) return undefined;
    return { at, instance, cls: d.readUInt32LE(at - 4), sensor: { bundle: d.readUInt32LE(at + 0x40), type: d[at + 0x44], index: d.readUInt16LE(at + 0x46) },
        slice: d.readInt32LE(at + 0x48), authority: d[at + 0x4c], ident: d.readUInt32LE(at + 0x50), sense: d.readUInt32LE(at + 0x54), auth: d.readUInt32LE(at + 0x58) };
}

// The host tag and lookup of every row of a bundle that has one: Map(index -> {tag, slice}). Row groups (areas, volumes, points) apart.
export function hosts(set, b) {
    const rows = new Map(), groups = [];
    for (const g of b.groups) for (const lookup of g.lookups) {
        const ld = set.tag(lookup);
        if (!ld || ld.length < 0x28) continue;
        const tag = ld.readUInt32LE(0x10), cls = ld.readUInt32LE(0x20), d = set.tag(tag), h = hostAt(d);
        if (!h) continue;
        const e = { lookup, tag, wrap: cls, slice: g.slice, phase: g.phase, base: ld.readUInt32LE(0x18), ...h, d };
        if (h.sensor.bundle === b.bundle && h.sensor.type === b.rows[h.sensor.index]?.type) { if (!rows.has(h.sensor.index)) rows.set(h.sensor.index, e); }
        else groups.push({ ...e, slice: g.slice });     // what stands for many rows has no row of its own to say where
    }
    return { rows, groups };
}
