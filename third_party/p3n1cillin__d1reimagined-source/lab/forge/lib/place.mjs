// SPDX-License-Identifier: GPL-2.0-or-later
// One area of a world (a slice set) with everything its own activity puts there: squads and who is in them, objects,
// trigger boxes, the ground its enemies fight on, named points and paths. Read from the packages, places in metres.
import { EMPTY, NO_NAME, floats, hex, list, pointer, string } from "./pkg.mjs";
import { bundle, hosts, ROW } from "./world.mjs";
import { placement } from "./static.mjs";

export const SQUAD_DEF = 0x808012d9;
const WRAP = { volumes: 0x80800937, ai: 0x80800548, objectives: 0x80800560, points: 0x80800962, paths: 0x80800869 };
const round = (v, k = 1000) => v.map(x => Math.round(x * k) / k);

// A squad's definition: { tag, name, members:[{ name, sets:[[{ at, template, ext }]] }], points, volumes }. The three
// sets of a member are its difficulties. A set with several entries picks one by weight for every body.
export function squadDefinition(set, tag) {
    const d = set.tag(tag);
    if (!d || set.info(tag).cls !== SQUAD_DEF) return undefined;
    const members = list(d, 0x20), points = list(d, 0x30), volumes = list(d, 0x40), out = { tag, d, name: d.readUInt32LE(8), space: d.readUInt32LE(0xc), members: [], points: [], volumes: [] };
    for (let i = 0; i < (members?.count ?? 0); i++) {
        const at = members.at + 0x38 * i, m = { at, name: d.readUInt32LE(at), sets: [] };
        for (const f of [8, 0x18, 0x28]) {
            const l = list(d, at + f), entries = [];
            for (let k = 0; k < (l?.count ?? 0); k++) {
                const to = pointer(d, l.at + 0x10 * k);
                if (to) entries.push({ index: k, weight: d.readUInt32LE(l.at + 0x10 * k + 12), ...placement(d, to.at) });
            }
            m.sets.push(entries);
        }
        out.members.push(m);
    }
    for (let i = 0; i < (points?.count ?? 0); i++) {
        const at = points.at + 0x30 * i;
        out.points.push({ position: round(floats(d, at, 3)), rotation: round(floats(d, at + 0x10, 4), 1e5), extra: [0xc, 0x20, 0x24, 0x28, 0x2c].map(o => d.readUInt32LE(at + o)) });
    }
    for (let i = 0; i < (volumes?.count ?? 0); i++) out.volumes.push({ position: round(floats(d, volumes.at + 0x90 * i, 3)), reach: d.readFloatLE(volumes.at + 0x90 * i + 0x5c) });
    return out;
}

// The name and value pairs an enemy is placed with (its weapon, whom it fights for): Map(hash -> hash).
const PROPERTIES = 0x80802b15, FIGHTER = 0x80801333;
export function memberProperties(d, entry) {
    const out = new Map(), bag = entry.extClass === PROPERTIES ? { at: entry.ext, cls: PROPERTIES } : entry.extClass === FIGHTER ? pointer(d, entry.ext) : undefined;
    if (bag?.cls !== PROPERTIES) return out;
    const l = list(d, bag.at + 0x10);
    for (let i = 0; i < (l?.count ?? 0); i++) out.set(d.readUInt32LE(l.at + 8 * i), d.readUInt32LE(l.at + 8 * i + 4));
    return out;
}

const centre = points => points.length ? round([0, 1, 2].map(k => points.reduce((n, p) => n + p.position[k], 0) / points.length)) : undefined;

// The trigger boxes (and kill boxes) of a bundle: { name, row, slice, box, base:[[x,y,z]], height }.
function volumes(d, at) {
    const l = list(d, at + 8) ?? list(d, at + 0x68), out = [];
    let found = l;
    if (!found || found.cls !== 0x8080082a) for (let o = 0; o < 0x100 && (!found || found.cls !== 0x8080082a); o += 8) found = list(d, at + o);
    if (found?.cls !== 0x8080082a) return out;
    for (let i = 0; i < found.count; i++) {
        const v = found.at + 0x120 * i, polygon = list(d, v + 0xd0), base = [];
        for (let k = 0; k < (polygon?.count ?? 0); k++) base.push(round(floats(d, polygon.at + 16 * k, 3)));
        out.push({ name: string(d, v), row: d.readUInt16LE(v + 0x12), slice: d.readInt32LE(v + 0x14), min: round(floats(d, v + 0xb0, 3)), max: round(floats(d, v + 0xc0, 3)), base, height: d.readFloatLE(v + 0xf0) });
    }
    return out;
}

// The areas the enemies hold: a polygon each, and the sets an objective's tasks name them by.
function areas(d, at) {
    const out = { areas: [], sets: [] };
    for (let o = 0; o < Math.min(d.length - at - 16, 0x200); o += 8) {
        const l = list(d, at + o);
        if (l?.cls === 0x8080148c && !out.areas.length) for (let i = 0; i < l.count; i++) {
            const a = l.at + 0x80 * i, polygon = list(d, a + 0x30), base = [];
            for (let k = 0; k < (polygon?.count ?? 0); k++) base.push(round(floats(d, polygon.at + 16 * k, 3)));
            out.areas.push({ name: string(d, a), id: d.readUInt32LE(a + 8), min: round(floats(d, a + 0x10, 3)), max: round(floats(d, a + 0x20, 3)), base, height: d.readFloatLE(a + 0x50) });
        }
        if (l?.cls === 0x80801330 && !out.sets.length) out.setsAt = l;
    }
    return out;
}

export function place(set, slice) {
    const out = { slice: slice.slice, bundles: [], squads: [], objects: [], volumes: [], areas: [], other: [] };
    for (const [kind, tags] of [["global", slice.global], ["authoritative", slice.authoritative], ["private", slice.private]]) for (const tag of tags) {
        const b = bundle(set, tag);
        if (!b) continue;
        const h = hosts(set, b), types = {};
        for (const r of b.rows) types[r.type] = (types[r.type] ?? 0) + 1;
        out.bundles.push({ tag, bundle: b.bundle, kind, types, rows: b.rows.length });
        for (const r of b.rows) {
            const e = h.rows.get(r.index), key = { bundle: b.bundle, type: r.type, index: r.index, name: r.name };
            if (r.type === ROW.squad && e) {
                const def = squadDefinition(set, e.d.readUInt32LE(e.at + 0x68));
                if (def) out.squads.push({ ...key, host: e.tag, slice: e.slice, definition: def.tag, at: centre(def.points) ?? centre(def.volumes), points: def.points.map(p => p.position), volumes: def.volumes,
                    members: def.members.map(m => ({ name: m.name, sets: m.sets.map(s => s.map(x => x.template)) })) });
            } else if (r.type === ROW.object && e) {
                const l = list(e.d, e.at + 0x68), places = [];
                for (let i = 0; i < (l?.count ?? 0); i++) { const p = placement(e.d, l.at + 0x90 * i); places.push({ template: p.template, position: round(p.position), rotation: round(p.rotation, 1e5), scale: p.scale }); }
                out.objects.push({ ...key, host: e.tag, slice: e.slice, size: e.d.length, picker: e.d.readUInt32LE(e.at + 0x90), places });
            } else out.other.push({ ...key, host: e?.tag, slice: e?.slice });
        }
        for (const g of h.groups) {
            if (g.wrap === WRAP.volumes) for (const v of volumes(g.d, g.at)) out.volumes.push({ bundle: b.bundle, group: g.tag, ...v });
            else if (g.wrap === WRAP.ai) { const a = areas(g.d, g.at); for (const x of a.areas) out.areas.push({ bundle: b.bundle, group: g.tag, ...x }); }
        }
    }
    return out;
}
