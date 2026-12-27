// SPDX-License-Identifier: GPL-2.0-or-later
// Turns a creation into changed tags of the game: who a squad is and where it comes in, the props that stand in the
// level, where the players start, what the objective display says and where its markers point. Everything is written over
// tags the area loads anyway (changes.mjs), and what comes from elsewhere is added to the area's load lists (loads.mjs).
import { createHash } from "node:crypto";
import { NO_NAME, fnv1, hex, list } from "./pkg.mjs";
import { memberProperties, squadDefinition } from "./place.mjs";
import { pointBytes, squadBytes, squadParts } from "./squads.mjs";
import { placements } from "./static.mjs";
import { STRINGS } from "./strings.mjs";
import { closure, load } from "./loads.mjs";
import { PROPERTY } from "./words.mjs";
import { bodyMembers, formation, quaternion, thing } from "../web/shared/format.mjs";

const PLACEMENT = 0x90, SPOT = 0x30, next = end => (end + 4 + 15) & ~15;
export const DEFAULT_SPOT = fnv1("default");
const NOWHERE = fnv1("forge_nowhere");
const keyOf = (d, e) => { const w = memberProperties(d, e).get(PROPERTY.weapon); return `${hex(e.template)}:${w ? hex(w) : "-"}`; };

// ---- squads

// One enemy as a set of its own: the list with a single entry, and everything that entry points at.
function alone(set, index) {
    const b = set.bytes, at = k => { const e = 16 + 16 * k; return e + Number(b.readBigInt64LE(e)); }, from = at(index), later = [];
    for (let k = 0; k < set.count; k++) if (at(k) > from) later.push(at(k));
    const body = b.subarray(from, later.length ? Math.min(...later) - 4 : b.length), out = Buffer.alloc(0x30 + body.length);
    out.writeUInt32LE(1, 0);
    b.copy(out, 8, 8, 16);
    out.writeBigInt64LE(0x20n, 16);
    b.copy(out, 24, 24 + 16 * index, 28 + 16 * index);
    out.writeUInt32LE(1, 28);
    out.writeUInt32LE(b.readUInt32LE(from - 4), 0x2c);
    body.copy(out, 0x30);
    return { count: 1, bytes: out };
}

// The member of some squad of the game that is this kind of enemy, the one nearest to home first.
export function donorOf(set, kind, home) {
    const [template] = kind.key.split(":"), wanted = Number(template);
    for (const near of [true, false]) for (const [tag, mi] of kind.donors) {
        if (home.has(tag) !== near) continue;
        const q = squadDefinition(set, tag), m = q?.members[mi], parts = m && squadParts(q.d).members[mi];
        if (!m) continue;
        const sets = m.sets.map((s, i) => { const k = s.findIndex(e => e.template === wanted && keyOf(q.d, e) === kind.key); return k < 0 ? undefined : alone(parts.sets[i], k); }), any = sets.find(Boolean);
        if (any) return { tag, near, name: m.name, sets: sets.map(s => s ?? any) };      // the same enemy on every difficulty
    }
    throw new Error(`Forge cannot find "${kind.name}" in the game any more.`);
}

// Writes the squads of the creation into the rows that carry them (story.mjs). Says which enemies come from elsewhere.
export function putSquads(ch, creation, carried, kinds, home) {
    const guests = new Set();
    for (const s of carried) {
        const t = thing(creation, s.id), spots = formation(t), who = bodyMembers(t);
        for (const r of s.rows) {
            const kind = kinds[t.members[r.member].enemy];
            if (!kind) throw new Error(`"${t.name ?? "A squad"}" has an enemy this version of the game does not have.`);
            const donor = donorOf(ch.set, kind, home), old = squadParts(ch.set.tag(r.definition));
            if (!home.has(kind.template)) guests.add(kind);
            ch.put(r.definition, squadBytes({ head: old.head, members: [{ name: donor.name, sets: donor.sets }], points: pointBytes(spots.filter((_, i) => who[i] === r.member).map(p => [...p.slice(0, 4), 0])) }));
        }
    }
    return [...guests];
}

// ---- where the players come in

// Rewrites the area's starting points. `groups`: [{ names: [hashes], spots: [[x, y, z, yaw]] }]. The names go into the
// area's first set; a point of another set that has one of them gives it up.
export function putStarts(ch, tags, groups) {
    const names = new Set(groups.flatMap(g => g.names)), [tag, ...others] = tags.filter(t => list(ch.set.tag(t), 8));
    if (!tag) return false;
    putSpawns(ch, tag, groups);
    for (const t of others) { const d = ch.set.tag(t), l = list(d, 8); for (let i = 0; i < l.count; i++) { const o = l.at + SPOT * i + 0x20; if (names.has(d.readUInt32LE(o))) ch.edit(t).writeUInt32LE(NOWHERE, o); } }
    return true;
}
export function putSpawns(ch, tag, groups) {
    const d = ch.set.tag(tag), l = list(d, 8), at = l.at, sample = Buffer.from(d.subarray(at, at + SPOT)), all = groups.flatMap(g => g.names.flatMap(n => g.spots.map(s => [n, s]))), out = Buffer.alloc(at + SPOT * all.length);
    d.copy(out, 0, 0, at);
    all.forEach(([name, [x, y, z, yaw = 0]], i) => {
        const o = at + SPOT * i;
        sample.copy(out, o);
        quaternion((yaw * Math.PI) / 180).forEach((v, k) => out.writeFloatLE(v, o + 4 * k));
        [x, y, z].forEach((v, k) => out.writeFloatLE(v, o + 16 + 4 * k));
        out.writeUInt32LE(name, o + 0x20);
    });
    out.writeBigUInt64LE(BigInt(out.length), 0);
    out.writeBigUInt64LE(BigInt(all.length), 8);
    out.writeUInt32LE(all.length, l.head);
    ch.put(tag, out);
}
// Room for a fireteam around one place: a row of three, two rows deep.
export const around = (p, yaw = 0, n = 6) => Array.from({ length: n }, (_, i) => { const a = (yaw * Math.PI) / 180, x = -1.4 * Math.floor(i / 3), y = ((i % 3) - 1) * 1.4; return [p[0] + x * Math.cos(a) - y * Math.sin(a), p[1] + x * Math.sin(a) + y * Math.cos(a), p[2] + 0.15, yaw]; });

// ---- scenery

// Which of a level's sets its loose scenery stands in: the one with the most plain things in it.
export const sceneryOf = facts => [...facts.scenery].filter(s => s.plain).sort((a, b) => (b.props ?? 0) - (a.props ?? 0) || b.plain - a.plain)[0]?.tag;

// Adds things to a placement set: [{ template, position, rotation, scale }]. They go behind the ones that are there, and
// what stands after the list moves down.
export function putScenery(ch, tag, things, salt = "forge") {
    if (!things.length) return;
    const d = ch.tag(tag), l = list(d, 8), end = l.at + PLACEMENT * l.count, shift = PLACEMENT * things.length, sample = placements(ch, tag).find(p => !p.ext), out = Buffer.alloc(d.length + shift);
    if (!sample) throw new Error("This level has no loose scenery to add to.");
    d.copy(out, 0, 0, end);
    d.copy(out, end + shift, end);
    for (let i = 0; i < l.count; i++) { const o = l.at + PLACEMENT * i + 0x88, rel = d.readBigInt64LE(o); if (rel) out.writeBigInt64LE(rel + BigInt(shift), o); }
    // Other lists of the tag that stand behind the placements move with them.
    for (let o = 0x18; o + 16 <= l.head - 4; o += 8) { const x = list(d, o); if (x && x.head > end) { out.writeBigInt64LE(d.readBigInt64LE(o + 8) + BigInt(shift), o + 8); o += 8; } }
    things.forEach((t, i) => {
        const o = end + PLACEMENT * i;
        d.copy(out, o, sample.at, sample.at + PLACEMENT);
        out.writeUInt32LE(t.template, o);
        t.rotation.forEach((v, k) => out.writeFloatLE(v, o + 0x20 + 4 * k));
        t.position.forEach((v, k) => out.writeFloatLE(v, o + 0x30 + 4 * k));
        out.writeFloatLE(t.scale ?? 1, o + 0x3c);
        // The same creation gives the same ids on every PC, so that everybody who has it stands in the same level.
        createHash("sha1").update(`${salt}:${i}`).digest().copy(out, o + 0x80, 0, 7);
    });
    out.writeBigUInt64LE(BigInt(out.length), 0);
    out.writeBigUInt64LE(BigInt(l.count + things.length), 8);
    out.writeUInt32LE(l.count + things.length, l.head);
    ch.put(tag, out);
}

// ---- the objective display

// The bytes of a language's texts with some of them replaced: Map(place in the list -> text). New letters go behind the
// old ones, and the first piece of the text is pointed at them.
export function textBytes(d, edits) {
    const chars = list(d, 0x38), defs = list(d, 0x48);
    if (!edits.size) return Buffer.from(d);
    const fresh = [], put = [];
    let more = chars.count;
    for (const [i, text] of edits) {
        const o = defs.at + 0x10 * i, part = o + Number(d.readBigInt64LE(o)), shift = d.readUInt16LE(part + 0x18), raw = Buffer.from(text, "utf8");
        for (let k = 0; k < raw.length; k++) raw[k] = (raw[k] - shift) & 0xff;
        put.push([i, part, chars.at + more, raw.length, [...text].length]);
        fresh.push(raw);
        more += raw.length;
    }
    fresh.push(Buffer.alloc(1));
    more++;
    const head = next(chars.at + more), move = head - defs.head, out = Buffer.alloc(d.length + move);
    d.copy(out, 0, 0, chars.at + chars.count);
    Buffer.concat(fresh).copy(out, chars.at + chars.count);
    d.copy(out, head - 4, defs.head - 4);
    out.writeUInt32LE(more, chars.head);
    out.writeBigUInt64LE(BigInt(more), 0x38);
    for (let i = 0; i < defs.count; i++) { const o = defs.at + 0x10 * i, rel = d.readBigInt64LE(o); if (rel) out.writeBigInt64LE(rel - BigInt(move), o + move); }
    for (const [i, part, at, size, count] of put) {
        out.writeBigInt64LE(BigInt(at - part - 8), part + 8);
        out.writeUInt16LE(size, part + 0x14);
        out.writeUInt16LE(count, part + 0x16);
        out.writeBigInt64LE(1n, defs.at + 0x10 * i + move + 8);
    }
    out.writeBigInt64LE(BigInt(head - 0x48 - 8), 0x50);
    out.writeBigUInt64LE(BigInt(out.length), 0);
    return out;
}
// Which texts can be replaced: the ones that have letters of the plain kind.
export function replaceable(d) {
    const chars = list(d, 0x38), defs = list(d, 0x48), out = new Set();
    for (let i = 0; i < (defs?.count ?? 0) && chars; i++) {
        const o = defs.at + 0x10 * i, part = o + Number(d.readBigInt64LE(o)), at = part + 8 + Number(d.readBigInt64LE(part + 8));
        if (Number(d.readBigInt64LE(o + 8)) && d.readUInt16LE(part + 0x14) && at >= chars.at && at < chars.at + chars.count) out.add(i);
    }
    return out;
}

// Gives each line of the display its own texts. The texts go over ones the area has and this story does not say; only
// the English ones, as those are what this list knows by heart.
export function putGoals(ch, facts, goals) {
    if (!facts.texts || !goals.length) return 0;
    const box = ch.set.tag(facts.texts.tag);
    if (ch.set.info(facts.texts.tag)?.cls !== STRINGS) return 0;
    const l = list(box, 8), english = box.readUInt32LE(0x18), can = replaceable(ch.set.tag(english)), known = new Map();
    for (let i = 0; i < l.count; i++) if (can.has(i)) known.set(box.readUInt32LE(l.at + 4 * i), i);
    const wanted = goals.flatMap(g => [[g, "title", 0xd0], [g, "about", 0xc8], [g, "label", 0xcc]]).filter(([g, k]) => g[k]?.trim()), own = new Set(goals.flatMap(g => [ch.set.tag(g.host).readUInt32LE(g.at + 0xd0), ch.set.tag(g.host).readUInt32LE(g.at + 0xc8)])), spare = [...known.keys()].filter(h => !own.has(h)), taken = new Set(), edits = new Map();
    let n = 0;
    for (const [g, k, field] of wanted) {
        const now = ch.tag(g.host).readUInt32LE(g.at + field);
        let h = known.has(now) && !taken.has(now) ? now : spare.find(x => !taken.has(x)) ?? [...known.keys()].find(x => !taken.has(x));
        if (h === undefined) break;
        taken.add(h);
        if (h !== now) ch.edit(g.host).writeUInt32LE(h, g.at + field);
        edits.set(known.get(h), g[k].trim());
        n++;
    }
    // A line without words of its own says nothing instead of the old thing.
    for (const g of goals) for (const [k, field] of [["about", 0xc8], ["label", 0xcc]]) if (!g[k]?.trim() && ch.tag(g.host).readUInt32LE(g.at + field) !== NO_NAME) ch.edit(g.host).writeUInt32LE(NO_NAME, g.at + field);
    ch.put(english, textBytes(ch.set.tag(english), edits));
    return n;
}

export function putMarks(ch, marks) {
    for (const m of marks) m.position.forEach((v, k) => ch.edit(m.group).writeFloatLE(v, m.at + 0x20 + 4 * k));
}

// ---- all of it, for one area of a mission or a raid

// facts: facts.mjs. told: what story.mjs made of it. kinds: the catalogue's enemies. start: the names a player may be
// told to come in at. loads: .list(root) is what a root loads, .of([world, slice]) all that is there in another place.
export function content(ch, creation, facts, told, kinds, { start = [], loads }) {
    const area = facts.slice, home = loads.list(facts.blueprint), here = creation.things.filter(t => t.area === area), report = { squads: told.squads.length, props: 0, texts: 0, guests: 0 };
    // Donors stand in the same bundles as the squads they replace, so a donor's own tag is at home when the area loads it.
    const guests = putSquads(ch, creation, told.squads, kinds, home);
    // An enemy from another place brings what it leans on there.
    for (const g of guests) report.guests += load(ch, facts.blueprint, closure(ch.set, [g.template], loads.of(g.at)));
    const starts = here.filter(t => t.type === "start"), first = starts.find(t => !t.checkpoint) ?? starts[0], groups = [];
    if (first) groups.push({ names: [...new Set([DEFAULT_SPOT, NO_NAME, ...start])], spots: around(first.position, first.yaw) });
    for (const [id, p] of Object.entries(told.plan.checkpoints)) { const t = thing(creation, id); groups.push({ names: [fnv1(p.name)], spots: around(t.position, t.yaw) }); }
    report.starts = Boolean(first) && putStarts(ch, facts.spawns, groups);
    report.props = putProps(ch, creation, facts, here.filter(t => t.type === "prop"), { loads, home, report });
    report.items = putItems(ch, facts, told.items ?? [], { loads, home, report });
    report.texts = putGoals(ch, facts, told.goals);
    putMarks(ch, told.marks);
    return report;
}

// The props of a creation, put among the level's own scenery.
export function putProps(ch, creation, facts, props, { loads, home, report }) {
    if (props.length) {
        const set = sceneryOf(facts), bubble = loads.list(facts.bubbleTag), away = new Map();
        putScenery(ch, set, props.map(p => ({ template: p.template, position: p.position, rotation: p.rotation ?? quaternion(((p.yaw ?? 0) * Math.PI) / 180), scale: p.scale })), creation.id);
        for (const p of props) if (!bubble.has(p.template)) away.set(p.template, p.from);
        for (const [t, from] of away) report.guests += load(ch, facts.bubbleTag, closure(ch.set, [t], home.has(t) ? home : loads.of(from)));
    }
    return props.length;
}

// Things the server puts out during play (a relic, a crate), each written over an object row of the area:
// [{ row: facts.items entry, template?, from?, position, yaw, spot? }]. Without a template the row keeps its own thing.
export function putItems(ch, facts, items, { loads, home, report }) {
    for (const i of items) {
        const d = ch.edit(i.row.host), at = i.row.places[i.spot ?? 0].at;
        if (i.template) {
            d.writeUInt32LE(i.template, at);
            d.writeBigInt64LE(0n, at + 0x88);           // what the old thing was told is not for the new one
            d.writeBigUInt64LE(1n, i.row.list[0]);      // and it lies in one place only
            d.writeUInt32LE(1, i.row.list[1]);
        }
        quaternion(((i.yaw ?? 0) * Math.PI) / 180).forEach((v, k) => d.writeFloatLE(v, at + 0x20 + 4 * k));
        i.position.forEach((v, k) => d.writeFloatLE(v, at + 0x30 + 4 * k));
        if (i.template && !home.has(i.template)) report.guests += load(ch, facts.blueprint, closure(ch.set, [i.template], loads.of(i.from)));
    }
    return items.length;
}

// A Crucible map's starting and returning spots.
export function putSpot(ch, row, [x, y, z, yaw = 0]) {
    const d = ch.edit(row.host);
    quaternion((yaw * Math.PI) / 180).forEach((v, k) => d.writeFloatLE(v, row.at + 4 * k));
    [x, y, z].forEach((v, k) => d.writeFloatLE(v, row.at + 0x10 + 4 * k));
}
