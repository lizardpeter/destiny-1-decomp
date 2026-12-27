// SPDX-License-Identifier: GPL-2.0-or-later
// What there is to work with when a creation is made playable: the rows of an area that can carry its squads, the
// orders its enemies can be given, the lines of the objective display, the markers, the player's starting points.
import { EMPTY, NO_NAME, floats, hex, list, rowRef } from "./pkg.mjs";
import { ROW, bundle, hosts } from "./world.mjs";
import { EXT, bubbleSets, placements, staticBubbles } from "./static.mjs";
import { STRINGS, strings } from "./strings.mjs";
import { squadDefinition } from "./place.mjs";

const LANDING = 46, RETURN = 47, SPOT = 0x70;     // row types of a Crucible map; a turn and a place at SPOT
const AREAS = 0x8080148c, SETS = 0x80801330, MARKS = 0x808005da, GROUP = { ai: 0x80800548, marks: 0x808008bc };
const near = v => Math.round(v * 1000) / 1000;
const find = (d, at, cls, reach = 0x200) => { for (let o = 0; o < reach && at + o + 16 <= d.length; o += 8) { const l = list(d, at + o); if (l?.cls === cls) return l; } return undefined; };

// The ground a bundle's enemies can hold: [{ row, min, max, base: [[x, y]], height }] in the order the sets count them.
function ground(d, at) {
    const l = find(d, at, AREAS), s = find(d, at, SETS), areas = [], sets = new Map();
    for (let i = 0; i < (l?.count ?? 0); i++) {
        const a = l.at + 0x80 * i, polygon = list(d, a + 0x30), base = [];
        for (let k = 0; k < (polygon?.count ?? 0); k++) base.push(floats(d, polygon.at + 16 * k, 2).map(near));
        areas.push({ row: d.readUInt32LE(a + 8), min: floats(d, a + 0x10, 3).map(near), max: floats(d, a + 0x20, 3).map(near), base, height: near(d.readFloatLE(a + 0x50)) });
    }
    for (let i = 0; i < (s?.count ?? 0); i++) {
        const r = s.at + 0x20 * i, m = list(d, r + 0x10), of = [];
        for (let k = 0; k < (m?.count ?? 0); k++) of.push(d.readUInt32LE(m.at + 8 * k + 4));
        sets.set(d.readUInt32LE(r + 8), of);
    }
    return { areas, sets };
}

// The tasks of an AI objective: { influencer, name, sets: [set rows] }.
export function tasks(d, at) {
    const names = list(d, at + 0x68), l = list(d, at + 0x78), out = [];
    for (let i = 0; i < (l?.count ?? 0); i++) {
        const t = l.at + 0x28 * i, options = list(d, t + 0x10), sets = [], full = [];
        for (let k = 0; k < (options?.count ?? 0); k++) {
            const o = options.at + 0x24 * k, ref = rowRef(d, o + 0x1c);
            full.push({ max_live: d.readInt32LE(o + 8), min_live: d.readInt32LE(o + 16), death_limit: d.readInt32LE(o + 12), ...(ref ? { firing_area: ref } : {}) });
            if (ref?.type === ROW.firingAreaSet) sets.push(ref.index);
        }
        out.push({ influencer: d.readUInt32LE(t + 0xc), name: i + 1 < (names?.count ?? 0) ? d.readUInt32LE(names.at + 4 * (i + 1)) : NO_NAME, sets, options: full });
    }
    return out;
}

// `loads` answers which tags the area brings along (reader.mjs loadList).
export function facts(set, world, slice, loads) {
    const out = { world: world.world, slice: slice.slice, region: slice.region, bubble: slice.staticBubble, bundles: [], squads: [], orders: [], areas: [], goals: [], marks: [], scenes: [], phases: [], items: [], landings: [], points: [] };
    const here = e => e && (e.slice === -1 || e.slice === slice.bubble);
    for (const [kind, tags] of [["global", slice.global], ["authoritative", slice.authoritative], ["private", slice.private]]) for (const tag of tags) {
        const b = bundle(set, tag);
        if (!b) continue;
        const h = hosts(set, b), named = new Set(), key = b.bundle, sets = new Map(), rows = [];
        for (const r of b.rows) {
            const e = h.rows.get(r.index), x = { name: r.name, type: r.type, index: r.index };
            if (e && e.ident !== NO_NAME && e.ident !== EMPTY && e.ident) x.ident = e.ident;
            if (e && r.type === ROW.actor) { const s = rowRef(e.d, e.at + 0x68); if (s?.bundle === key) named.add(s.index); }
            if (e && r.type === ROW.squad) {
                const def = squadDefinition(set, e.d.readUInt32LE(e.at + 0x68));
                if (def) {
                    x.cells = def.members.map(m => m.sets[0]?.length ?? 0);
                    x.members = def.members.map(m => m.name);
                    if (here(e) && kind !== "global") out.squads.push({ bundle: key, index: r.index, name: r.name, definition: def.tag, empty: !def.members.length });
                }
            }
            if (e && r.type === ROW.objective) { x.tasks = tasks(e.d, e.at); if (here(e)) out.orders.push({ bundle: key, index: r.index, name: r.name, tasks: x.tasks }); }
            if (e && r.type === ROW.sequence) {
                x.scene = e.d.readUInt32LE(e.at + 0x68) !== EMPTY;
                x.seconds = near(e.d.readFloatLE(e.at + 0x6c));
                if (here(e) && x.scene) out.scenes.push({ bundle: key, index: r.index, name: r.name, seconds: x.seconds });
            }
            if (e && r.type === ROW.playerObjective && here(e)) out.goals.push({ bundle: key, index: r.index, name: r.name, host: e.tag, at: e.at, about: e.d.readUInt32LE(e.at + 0xc8), label: e.d.readUInt32LE(e.at + 0xcc), title: e.d.readUInt32LE(e.at + 0xd0) });
            // Objects the server can put out: a chest, a relic, a crate. `places` are where in the host each of its spots is written.
            if (e && r.type === ROW.object && here(e) && kind !== "global") { const l = list(e.d, e.at + 0x68), places = []; for (let i = 0; i < (l?.count ?? 0); i++) { const at = l.at + 0x90 * i; places.push({ at, template: e.d.readUInt32LE(at), plain: !Number(e.d.readBigInt64LE(at + 0x88)) }); } if (places.length) out.items.push({ bundle: key, index: r.index, name: r.name, host: e.tag, list: [e.at + 0x68, l.head], places }); }
            // A Crucible map's own: where a team begins (six spots a side, one for each player of a free-for-all) and where players come back.
            if (e && r.type === LANDING) out.landings.push({ index: r.index, host: e.tag, at: e.at + SPOT, team: e.d.readInt32LE(e.at + 0x90) });
            if (e && r.type === RETURN) out.points.push({ index: r.index, host: e.tag, at: e.at + SPOT });
            if (r.type === ROW.navPoint) out.phases.push({ bundle: key, index: r.index, name: r.name });
            rows.push(x);
        }
        for (const q of out.squads) if (q.bundle === key && named.has(q.index)) q.named = true;
        for (const g of h.groups) {
            if (g.wrap === GROUP.ai && here(g)) {
                const a = ground(g.d, g.at), from = out.areas.length;
                for (const x of a.areas) out.areas.push({ bundle: key, ...x });
                for (const [row, of] of a.sets) sets.set(row, of.map(i => from + i));
            } else if (g.wrap === GROUP.marks) {
                const l = find(g.d, g.at, MARKS, 0x100), refs = find(g.d, g.at, 0x808003e0, 0x100);
                for (let i = 0; i < (l?.count ?? 0); i++) out.marks.push({ bundle: key, index: g.d.readUInt32LE(l.at + 0x30 * i + 4), group: g.tag, at: l.at + 0x30 * i, slice: g.slice, name: refs ? b.rows[g.d.readUInt32LE(l.at + 0x30 * i + 4)]?.name : "" });
            }
        }
        for (const o of out.orders) if (o.bundle === key) for (const t of o.tasks) t.areas = [...new Set(t.sets.flatMap(s => sets.get(s) ?? []))];
        out.bundles.push({ bundle: key, tag, kind, slotted: b.slotted, rows });
    }
    // The texts of the objective display: the container of the area that knows the titles.
    const titles = new Set(out.goals.map(g => g.title));
    let best;
    for (const t of loads) if (set.info(t)?.cls === STRINGS) { const s = strings(set, t); let n = 0; for (const h of titles) if (s.has(h)) n++; if (n && (!best || n > best.n)) best = { n, tag: t, hashes: [...s.keys()] }; }
    out.texts = best ? { tag: best.tag, hashes: best.hashes } : null;
    // Where the area keeps the players' starting points, and the sets its scenery stands in.
    const bubble = staticBubbles(set, world.static)[slice.staticBubble], seen = new Set();
    out.spawns = []; out.scenery = [];
    for (const s of bubbleSets(set, bubble)) {
        const all = placements(set, s);
        for (const p of all) if (p.extClass === EXT.spawns) { const t = p.d.readUInt32LE(p.ext + 0xc); if (t !== EMPTY && !seen.has(t)) { seen.add(t); out.spawns.push(t); } }
        out.scenery.push({ tag: s, count: all.length, plain: all.filter(p => !p.ext).length });
    }
    out.bubbleTag = bubble; out.blueprint = slice.blueprint;
    return out;
}
