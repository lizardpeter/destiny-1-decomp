// SPDX-License-Identifier: GPL-2.0-or-later
// What there is to build in: every world of the game with its areas, their names, and what each one brings along.
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { EMPTY, hex, list } from "./pkg.mjs";
import { CACHE, FIXTURES, readTable } from "./project.mjs";
import { ROW, bundle, hosts, scenario, worldTags } from "./world.mjs";
import { staticBubbles, staticWorldOf, staticWorlds } from "./static.mjs";
import { globalStrings, strings } from "./strings.mjs";
import { entity, modelTag, nameHashes } from "./entity.mjs";
import { memberProperties, squadDefinition } from "./place.mjs";
import { BOSSES, FACTIONS, FACTION_RACE, PROPERTY, UNITS, WEAPONS } from "./words.mjs";

const VERSION = 10;
const DESTINATIONS = { cosmo: "Earth", venus: "Venus", moon: "Moon", mars: "Mars", hiveship: "Dreadnaught", cosmo_plaguelands: "Plaguelands", moon_hive_raid1: "Moon", reef: "The Reef",
    mercury: "Mercury", impactsite: "Phobos", city_tower: "The Tower", observatory_iron: "Iron Temple", fenrir_research: "Plaguelands", fenrir_fireworks: "Plaguelands" };
const KINDS = [["raid", /RAID/], ["strike", /NIGHTFALL|STRIKE/i], ["story", /STORY|QUEST/], ["patrol", /EXPLORE|PATROL/], ["crucible", /PVP/], ["social", /SOCIAL/], ["arena", /ARENA|PRISON/i]];
// Which people an enemy belongs to, by the name the game shows for it.
const RACES = [["Taken", /\btaken\b|^blight|shadow of/i], ["Fallen", /dreg|vandal|captain|servitor|shank|skiff|walker|splicer|wretch|baron|kell|archon|pilgrim|tank/i],
    ["Hive", /thrall|acolyte|knight|wizard|ogre|shrieker|tomb|deathsinger|swordbearer|hive|crota|oryx/i], ["Vex", /goblin|hobgoblin|harpy|minotaur|hydra|cyclops|descendant|praetorian|templar|oracle|vex|gorgon|gate ?lord|atheon|supplicant/i],
    ["Cabal", /legionary|phalanx|centurion|colossus|psion|goliath|gladiator|harvester|interceptor|bracus|val |valus|primus|cabal/i]];
export const raceOf = name => RACES.find(([, r]) => r.test(name ?? ""))?.[0];

const kindOf = (type, world) => (/^pvp_|^ambient_pvp/.test(world) ? "crucible" : /^arena|^pvp_arena/.test(world) ? "arena" : KINDS.find(([, r]) => r.test(type))?.[0] ?? (/^act_|^mission_/.test(world) ? "story" : /^strike|portal/.test(world) ? "strike" : /raid/.test(world) ? "raid" : /patrol|ambient/.test(world) ? "patrol" : "other"));

// The names of templates (enemies above all), each worked out once.
export class Names {
    constructor(set) { this.set = set; this.text = globalStrings(set); this.known = new Map(); }
    of(template) {
        let n = this.known.get(template);
        if (n === undefined) {
            const e = entity(this.set, template), hashes = e ? nameHashes(this.set, e) : [];
            n = e ? { name: hashes.map(h => this.text.characters.get(h)).find(Boolean) ?? null, model: modelTag(e)?.tag ?? null, kinds: e.parts.map(p => (p.kind ? p.kind.cls : p.cls) & 0xffff) } : null;
            this.known.set(template, n);
        }
        return n;
    }
}

function activityTable() {
    const byWorld = new Map();
    let head;
    for (const row of readTable(join(FIXTURES, "worlds", "activities.tsv"))) {
        if (row[0] === "index") { head = row; continue; }
        const a = Object.fromEntries((head ?? "index hash name type world start_region start_source start_public private_start sensor_group status evidence".split(" ")).map((k, i) => [k, row[i]]));
        if (!a.world || a.world === "-") continue;
        if (!byWorld.has(a.world)) byWorld.set(a.world, []);
        byWorld.get(a.world).push({ index: Number(a.index), hash: a.hash, name: a.name, type: a.type, start: Number(a.start_region), group: a.sensor_group });
    }
    return byWorld;
}

// Reads it all once and keeps it; `progress(done, of, what)` is told how far it is.
export function catalog(set, progress = () => {}) {
    const file = join(CACHE, "catalog.json"), stamp = `${VERSION}:${set.stamp}`;
    if (existsSync(file)) { try { const c = JSON.parse(readFileSync(file, "utf8")); if (c.stamp === stamp) return c; } catch { /* made again below */ } }
    const worlds = worldTags(set), statics = staticWorlds(set), names = new Names(set), activities = activityTable(), regions = new Map(), bundles = new Map(), out = { stamp, worlds: [] };
    const scenarios = [...worlds].map(([name, tag]) => ({ name, tag, sc: scenario(set, tag), d: set.tag(tag) }));
    for (const s of scenarios) {
        const t = s.d.readUInt32LE(0x28), texts = t !== EMPTY && t !== 0 && set.info(t) ? strings(set, t) : new Map();
        for (const x of s.sc.slices) if (texts.has(x.region) && !regions.has(x.region)) regions.set(x.region, texts.get(x.region));
    }
    // Every kind of enemy the squads of the game hold: { template, name, weapon, faction, race, rank, donors: [[squad, member, set, entry]] }.
    const beasts = new Map(), kinds = new Map();
    const squadKinds = tag => {
        if (kinds.has(tag)) return kinds.get(tag);
        const found = new Set(), q = squadDefinition(set, tag);
        (q?.members ?? []).forEach((m, mi) => m.sets.forEach((s, si) => s.forEach((e, ei) => {
            const n = names.of(e.template);
            if (!n || !n.kinds.includes(0x13e3)) return;
            const p = memberProperties(q.d, e), weapon = p.get(PROPERTY.weapon), faction = p.get(PROPERTY.faction), key = `${hex(e.template)}:${weapon ? hex(weapon) : "-"}`;
            let k = beasts.get(key);
            if (!k) {
                const [boss, people] = BOSSES.get(e.template) ?? [], name = (boss ?? n.name ?? UNITS.get(p.get(PROPERTY.unit)) ?? UNITS.get(m.name) ?? "Unknown").trim();
                k = { key, template: e.template, name, weapon: weapon ? WEAPONS.get(weapon) ?? null : null, faction: FACTIONS.get(faction) ?? null, race: people ?? raceOf(name) ?? FACTION_RACE.get(faction) ?? null, rank: si, model: n.model, uses: 0, donors: [], ...(boss || /, (hand|fist|will|the will) |^valus|^val /i.test(name) ? { boss: true } : {}) };
                beasts.set(key, k);
            }
            k.uses++;
            k.rank = Math.min(k.rank, si);
            if (k.donors.length < 24 && !k.donors.some(d => d[0] === tag)) k.donors.push([tag, mi, si, ei]);
            found.add(key);
        })));
        kinds.set(tag, [...found]);
        return kinds.get(tag);
    };
    const summary = tag => {
        if (!bundles.has(tag)) {
            const b = bundle(set, tag), s = { squads: 0, objects: 0, volumes: 0, spawns: 0, phases: 0, enemies: {} };
            if (b) {
                for (const r of b.rows) {
                    if (r.type === ROW.squad) s.squads++; else if (r.type === ROW.object) s.objects++; else if (r.type === ROW.volume) s.volumes++;
                    else if (r.type === 46 || r.type === 47) s.spawns++; else if (r.type === 60) s.phases++;
                }
                if (s.squads) for (const [i, h] of hosts(set, b).rows) if (b.rows[i].type === ROW.squad) for (const n of squadKinds(h.d.readUInt32LE(h.at + 0x68))) s.enemies[n] = (s.enemies[n] ?? 0) + 1;
            }
            bundles.set(tag, s);
        }
        return bundles.get(tag);
    };
    scenarios.forEach(({ name, tag, sc }, i) => {
        progress(i, scenarios.length, name);
        const st = staticWorldOf(statics, sc), own = activities.get(name) ?? [], first = own[0], kind = kindOf(first?.type ?? "", name);
        const w = { world: name, tag, destination: sc.destination, planet: kind === "crucible" ? "Crucible" : DESTINATIONS[sc.destination] ?? null, title: first?.name && first.name !== "-" ? first.name : null, kind,
            activities: own.map(a => ({ index: a.index, name: a.name, type: a.type, start: a.start, hash: a.hash, group: a.group })), static: st ?? null, slices: [] };
        const bubbles = st ? staticBubbles(set, st) : [];
        for (const s of sc.slices) {
            if (!s.valid || !s.blueprint || s.blueprint === EMPTY) continue;
            const sum = { squads: 0, objects: 0, volumes: 0, spawns: 0, phases: 0, enemies: {} };
            for (const b of new Set([...s.authoritative, ...s.private])) { const x = summary(b); for (const k of ["squads", "objects", "volumes", "spawns", "phases"]) sum[k] += x[k]; for (const [n, c] of Object.entries(x.enemies)) sum.enemies[n] = (sum.enemies[n] ?? 0) + c; }
            sum.phases = [...s.global, ...s.authoritative, ...s.private].reduce((n, b) => n + summary(b).phases, 0);       // the parts of a mission stand in what every area loads
            for (const k of Object.keys(sum.enemies)) { const b = beasts.get(k); if (!b.at || (b.public && !s.public)) { b.at = [name, s.slice]; b.public = s.public; } }
            const races = [...new Set(Object.keys(sum.enemies).map(k => beasts.get(k)?.race).filter(Boolean))];
            w.slices.push({ slice: s.slice, public: s.public, region: s.region, name: regions.get(s.region) ?? null, bubble: s.staticBubble, has: bubbles[s.staticBubble] !== undefined, ...sum, races });
        }
        out.worlds.push(w);
    });
    // A kind the game has no name for goes by the name of its twin, the same body under another name.
    const twins = new Map();
    for (const b of beasts.values()) if (b.name !== "Unknown" && b.model && !b.boss && (twins.get(b.model)?.uses ?? 0) < b.uses) twins.set(b.model, b);
    for (const b of beasts.values()) { delete b.public; const t = b.name === "Unknown" ? twins.get(b.model) : undefined; if (t) { b.name = t.name; b.race ??= t.race; } }
    out.enemies = Object.fromEntries(beasts);
    progress(scenarios.length, scenarios.length, "done");
    mkdirSync(CACHE, { recursive: true });
    writeFileSync(file, JSON.stringify(out));
    return out;
}
