// SPDX-License-Identifier: GPL-2.0-or-later
// A Crucible map, and a game mode where players meet players. The match itself (lobby, clock, rounds, points, results)
// is run by the project's own match host from data; Forge writes that data and moves what the map holds: where the teams
// begin and players come back, the zones, the ammo, and what lies in the map's spare places (a relic, a power-up).
import { cpSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { FIXTURES, readTable } from "./project.mjs";
import { around, putItems, putProps, putSpot } from "./content.mjs";
import { LETTERS, MODES, sidesOf } from "../web/shared/format.mjs";
import { ITEMS } from "../web/shared/items.mjs";

const text = path => readFileSync(path, "utf8").replace(/^\uFEFF/, "");

// How the things of a creation fill the map's rows: { spots: [{ row, at }], items: [{ row, template?, from?, position, yaw, spot, there }] }.
export function mapPlan(c, facts) {
    const all = type => c.things.filter(t => t.type === type), spots = [], items = [], named = re => facts.items.filter(i => re.test(i.name));
    // Room for several players around every spot that has to serve more than one of them.
    const share = (rows, things) => rows.forEach((row, i) => { const t = things[i % things.length], n = Math.ceil(rows.length / things.length); spots.push({ row, at: around(t.position, t.yaw, n)[Math.floor(i / things.length)] }); });
    const spawns = all("spawn"), any = spawns.filter(s => !s.team);
    // Somebody who looks around alone begins where the side they picked begins, whatever the game takes them for.
    const picked = c.alone ? spawns.filter(s => s.team === c.alone) : [];
    if (picked.length) for (const row of facts.landings) spots.push({ row, at: [...picked[0].position, picked[0].yaw ?? 0] });
    else for (const team of [0, 1]) { const own = spawns.filter(s => s.team === team + 1); if (own.length) share(facts.landings.filter(l => l.team === team), own); }
    if (any.length) { share(facts.points, any); const alone = facts.landings.filter(l => l.team > 1); if (alone.length && !picked.length) share(alone, any); }
    // The zones of Control, by their letter.
    named(/^dominion\.zones\[\d\]$/).forEach((row, i) => { const t = all("capture").find(z => z.letter === LETTERS[i]); if (t) items.push({ row, position: t.position, yaw: t.yaw }); });
    // Crates: the maker's take the places of the map's, there from the start; what is left of the map's stays away.
    const crates = (heavy, rows) => { const mine = all("ammo").filter(a => (a.ammo === "heavy") === heavy); if (mine.length) rows.forEach((row, i) => { const t = mine[i]; row.places.forEach((_, spot) => items.push({ row, spot, position: (t ?? mine[0]).position, yaw: (t ?? mine[0]).yaw, there: Boolean(t), gone: !t })); }); };
    crates(false, named(/special_ammo\[\d\]$/));
    crates(true, [...named(/neutral_heavy_spawner$/), ...named(/heavy_ammo_spawner\[\d\]$/)]);
    // What does not belong to the map lies in the seven places of the Salvage relics.
    const free = named(/^salvage\.relics\[\d\]$/), relics = all("relic");
    if (relics.length > free.length) throw new Error(`A Crucible map has room for ${free.length} relics, and there are ${relics.length}.`);
    relics.forEach((t, i) => { const it = ITEMS[t.item]; if (!it) throw new Error(`This version of Forge does not know the relic "${t.item}".`); items.push({ row: free[i], template: it.template, from: it.from, position: t.position, yaw: t.yaw, there: true, carry: it.carry }); });
    return { spots, items };
}

export function putMap(ch, c, facts, plan, { loads }) {
    const home = loads.list(facts.blueprint), report = { squads: 0, texts: 0, guests: 0, starts: plan.spots.length };
    for (const s of plan.spots) putSpot(ch, s.row, s.at);
    report.items = putItems(ch, facts, plan.items, { loads, home, report });
    report.props = putProps(ch, c, facts, c.things.filter(t => t.type === "prop"), { loads, home, report });
    // Where each side begins, as the map has it now.
    const at = l => { const d = ch.tag(l.host); return [0x10, 0x14, 0x18].map(k => Math.round(d.readFloatLE(l.at + k) * 100) / 100); };
    const of = team => facts.landings.filter(l => c.alone || l.team === team - 1).map(at);
    report.begin = { 1: of(1), 2: of(2) };
    return report;
}

// ---- what the servers are told

// An object row that is there (value type 0x808007D9 of build 56578: its first life, present, no owner; a command without
// words says that a player can pick it up and carry it).
const OBJECT = 0x808007d9, CARRY = 0x8080063a;
export function objectThere(carry, there = true) {
    const b = Buffer.alloc(240);
    b.writeUInt32LE(1, 0); b[8] = there ? 1 : 0; b.writeUInt32LE(0x811c9dc5, 0xc); b[0x10] = 0xff; b.writeInt16LE(-1, 0x12);
    if (carry) { b.writeUInt32LE(1, 0x20); b.writeUInt32LE(CARRY, 0x30); }
    return b;
}

// The rows the match host serves on this map, as its own generated list has them, with our objects put out:
// "group type index has_a has_b [value type, value]" a line.
export function rowList(world, slice, items) {
    const [, ...sets] = readTable(join(FIXTURES, "worlds", "slice-sets.tsv")), row = sets.find(r => r[0] === world && r[1] === String(slice)), there = new Map(items.filter(i => i.there || i.gone).map(i => [`${i.row.bundle}:4:${i.row.index}`, objectThere(i.carry, i.there)]));
    if (!row) throw new Error(`The project's tables do not know ${world}.`);
    const tags = new Set([9, 10, 11].flatMap(k => (row[k] && row[k] !== "-" ? row[k].split(",") : []))), bundles = readTable(join(FIXTURES, "worlds", "bundles.tsv")).filter(b => tags.has(b[0])), seen = new Set(), out = [`# ${world}, with what Forge puts there`];
    for (const tag of tags) for (const [, group, bubble, clients] of bundles.filter(b => b[0] === tag)) {
        if (bubble !== "-1" && bubble !== String(Math.floor(slice / 8))) continue;
        for (const c of clients.split(" ")) {
            const [type, index, has] = c.split(":"), key = `${Number(group)}:${type}:${index}`, value = there.get(key);
            if (!type || seen.has(key)) continue;
            seen.add(key); there.delete(key);
            out.push(`${group} 0x${Number(type).toString(16)} ${index} ${value ? 1 : has[0]} ${has[1]}${value ? ` 0x${OBJECT.toString(16)} ${value.toString("hex")}` : ""}`);
        }
    }
    if (there.size) throw new Error("The map does not serve one of the rows Forge wants to use.");
    return out.join("\n") + "\n";
}

// The project's match rules with the creation's own in place of the mode it is played as. `alone`: one player is enough.
export function matchRules(dir, c, { alone = false } = {}) {
    cpSync(join(FIXTURES, "activities"), dir, { recursive: true });
    const path = join(dir, "crucible.json"), all = JSON.parse(text(path)), m = c.match, own = MODES[m.mode], rounds = own.rounds ? m.rounds || own.rounds : 0, base = alone ? "rumble" : own.base, mode = all.modes.find(x => x.id === base), points = { ...own.points, ...m.points };
    if (!mode) throw new Error(`The project's match host does not know the mode ${base}.`);
    if (alone) Object.assign(mode, { teams: 0, team_size: 1, max_players: 1, score_limit: null, time_limit_s: null, rounds: null, mercy_lead: null });
    else {
        mode.name = c.title;
        // A Private Match takes six a side in every mode of two sides, also where the playlist of that name takes fewer.
        const size = Math.max(mode.team_size, own.side ?? 0, ...sidesOf(c).map(s => s.players));
        if (mode.teams === 2) Object.assign(mode, { team_size: size, max_players: 2 * size });
        mode.score_limit = rounds ? null : m.score || null;
        mode.time_limit_s = rounds ? null : m.minutes ? Math.round(m.minutes * 60) : null;
        mode.rounds = rounds ? { wins_needed: rounds, time_limit_s: Math.round((m.minutes || own.minutes) * 60), respawn: false } : null;
        mode.mercy_lead = null;
        const names = { kill: ["player_kill", "both"], assist: ["player_assist", "player"], zone: ["zone_captured", "both"], revive: ["player_revive", "both"], fall: ["player_death", "both"] };
        mode.scoring = mode.scoring.filter(s => s.stat !== "score" || !Object.values(names).some(([n]) => n === s.incident));
        for (const [k, [incident, credit]] of Object.entries(names)) if (points[k]) mode.scoring.push({ incident, points: points[k], stat: "score", credit: rounds ? "player" : credit });       // the board shows a side's rounds
    }
    writeFileSync(path, JSON.stringify(all));
    return { mode: mode.id, playlist: all.playlists.find(p => p.mode === mode.id && !p.flavours.length)?.hash };
}

// The project's table of Crucible maps, with this one served from our list.
export function mapTable(dir, world, slice, items, playlist) {
    mkdirSync(dir, { recursive: true });
    const list = join(dir, "rows.txt");
    writeFileSync(list, rowList(world, slice, items));
    const lines = text(join(FIXTURES, "scripts", "crucible-activities.txt")).split(/\r?\n/), at = lines.findIndex(l => l.split(/\s+/)[1] === world);
    if (at < 0) throw new Error(`The project's match host does not know the map ${world}.`);
    lines[at] = lines[at].replace("@generated", list) + (playlist ? ` playlist=0x${playlist.toString(16)}` : "");
    writeFileSync(join(dir, "maps.txt"), lines.join("\n"));
    return { index: Number(lines[at].split(" ")[0]), table: join(dir, "maps.txt") };
}
