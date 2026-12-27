// SPDX-License-Identifier: GPL-2.0-or-later
// Answers what the editor asks about the game: the catalogue, one area with its palette, its level, a model. Runs in
// its own thread (server.mjs talks to it), keeps every answer in the cache on this PC and opens the game only for new ones.
import { existsSync, mkdirSync, readFileSync, readdirSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import { isMainThread, parentPort } from "node:worker_threads";
import { EMPTY, floats, hex, list, packageOf, tagOf } from "./pkg.mjs";
import { CACHE, openGame } from "./project.mjs";
import { Names, catalog } from "./catalog.mjs";
import { scenario } from "./world.mjs";
import { manifest, spawnPoints, staticBubbles } from "./static.mjs";
import { ENTITY, entity } from "./entity.mjs";
import { level } from "./geometry.mjs";
import { modelOf } from "./models.mjs";
import { place, squadDefinition } from "./place.mjs";
import { facts } from "./facts.mjs";
import { writeLevel } from "./levelfile.mjs";
import { build } from "./build.mjs";
import { search, texts } from "./names.mjs";
import { BOSSES } from "./words.mjs";

const VERSION = { place: 11, facts: 3, level: 11, model: 11 };
export const PROP = 0x0493;
// Parts that make a template something else than scenery: a character, a weapon, a vehicle, a limb of an enemy.
const NOT_PROPS = [0x13e3, 0x2719, 0x2598, 0xdb7e, 0x2663, 0x24f0, 0x08b2, 0x052b, 0x2be7];

let names, known;
const game = () => openGame();
const nameTable = () => (names ??= new Names(game()));
// Worked out once and kept in the cache; what an older version of Forge kept under the same name goes.
const kept = (path, make) => {
    if (existsSync(path)) return readFileSync(path);
    const made = make(), bytes = Buffer.isBuffer(made) ? made : Buffer.from(JSON.stringify(made));
    mkdirSync(dirname(path), { recursive: true });
    writeFileSync(path + ".new", bytes);
    renameSync(path + ".new", path);
    const dir = dirname(path), own = basename(path), stem = own.replace(/\.v\d+\.\w+$/, "");
    for (const n of readdirSync(dir)) if (n !== own && n.replace(/\.v\d+\.\w+$/, "") === stem && /\.v\d+\.\w+$/.test(n)) rmSync(join(dir, n), { force: true });
    return bytes;
};

export function getCatalog(progress) {
    if (known) return known;
    const file = join(CACHE, "catalog.json");
    if (process.env.FORGE_OFFLINE && existsSync(file)) return (known = JSON.parse(readFileSync(file, "utf8")));
    return (known = catalog(game(), progress));
}
export function findSlice(world, slice) {
    const c = getCatalog(), w = c.worlds.find(w => w.world === world), s = w?.slices.find(s => s.slice === slice);
    if (!s) throw new Error(`There is no area ${slice} in ${world}.`);
    return { w, s };
}

// Every tag a root (a slice's blueprint, a bubble) loads.
const lists = new Map();
export function loadList(set, root) {
    if (!lists.has(root)) {
        const info = set.info(root), m = info?.type === 128 ? manifest(set, info.cls) : undefined, out = new Set();
        if (m) for (const [p, l] of m.packages) for (const e of l) out.add(tagOf(p, e));
        lists.set(root, out);
        if (lists.size > 12) lists.delete(lists.keys().next().value);
    }
    return lists.get(root);
}

export function modelBox(set, tag) {
    const d = set.tag(tag), meshes = d && list(d, 0x10), lo = [Infinity, Infinity, Infinity], hi = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < (meshes?.count ?? 0); i++) {
        const s = floats(d, meshes.at + 0xa0 * i, 3), t = floats(d, meshes.at + 0xa0 * i + 0x10, 3);
        for (let k = 0; k < 3; k++) { lo[k] = Math.min(lo[k], t[k] - Math.abs(s[k])); hi[k] = Math.max(hi[k], t[k] + Math.abs(s[k])); }
    }
    return lo[0] < hi[0] ? [...lo, ...hi].map(v => Math.round(v * 100) / 100) : null;
}

// How a prop behaves, by the parts it has.
function propKind(kinds) {
    if (kinds.includes(0x2ab9) || kinds.includes(0x12fd)) return "zone";
    if (kinds.includes(0x0377)) return "breakable";
    if (kinds.includes(0x06f9)) return "loose";
    return "fixed";
}
export const isProp = n => n?.model && n.kinds.includes(PROP) && !NOT_PROPS.some(k => n.kinds.includes(k));

export function propsOf(set, roots) {
    const out = [], seen = new Set();
    for (const [from, root] of roots) for (const t of loadList(set, root)) {
        if (seen.has(t) || set.info(t)?.cls !== ENTITY) continue;
        seen.add(t);
        const n = nameTable().of(t);
        if (!isProp(n)) continue;
        const box = modelBox(set, n.model);
        if (!box) continue;
        out.push({ template: t, model: n.model, box, kind: propKind(n.kinds), from });
    }
    return out;
}

export function getPlace(world, slice) {
    const { w, s } = findSlice(world, slice);
    return kept(join(CACHE, "places", `${world}-${slice}.v${VERSION.place}.json`), () => {
        const set = game(), sl = scenario(set, w.tag).slices.find(x => x.slice === slice), bubble = staticBubbles(set, w.static)[s.bubble], p = place(set, sl), c = getCatalog();
        const enemies = {};
        for (const q of p.squads) for (const m of q.members) m.sets = undefined;
        for (const k of Object.keys(s.enemies)) enemies[k] = c.enemies[k];
        for (const q of p.squads) {
            const def = squadDefinition(set, q.definition);
            q.members = def.members.map(m => ({ name: m.name, template: m.sets[0]?.[0]?.template ?? null, called: BOSSES.get(m.sets[0]?.[0]?.template)?.[0] ?? nameTable().of(m.sets[0]?.[0]?.template ?? 0)?.name?.trim() ?? null }));
        }
        // What a build can use of the area (facts.mjs): room for squads, objects and lines of the display, its scenes, and a map's own spots.
        const f = JSON.parse(getFacts(world, slice)), own = q => q.named || q.empty, spot = r => { const d = set.tag(r.host); return { position: floats(d, r.at + 0x10, 3).map(v => Math.round(v * 1000) / 1000), yaw: yaw(floats(d, r.at, 4)) }; };
        const yaw = q => Math.round((Math.atan2(2 * (q[3] * q[2] + q[0] * q[1]), 1 - 2 * (q[1] * q[1] + q[2] * q[2])) * 180) / Math.PI);
        return { world, slice, name: s.name, title: w.title, planet: w.planet, kind: w.kind, public: s.public, bubble: s.bubble, static: w.static, enemies,
            props: propsOf(set, [["activity", sl.blueprint], ["level", bubble]]),
            spawns: spawnPoints(set, bubble).map(x => ({ name: x.name, position: x.position.map(v => Math.round(v * 1000) / 1000), yaw: yaw(x.rotation) })),
            room: { squads: new Set(f.squads.filter(q => !own(q)).map(q => q.definition)).size, items: f.items.length, goals: f.goals.filter(g => g.bundle === f.phases[0]?.bundle).length, parts: f.phases.length },
            scenes: f.scenes, match: f.landings.length ? { landings: f.landings.map(l => ({ team: l.team, ...spot(l) })), points: f.points.map(spot) } : null,
            squads: p.squads, objects: p.objects, volumes: p.volumes, areas: p.areas, bundles: p.bundles,
            rows: p.other.filter(r => [3, 5, 17, 28, 29, 30, 32, 33, 45, 46, 47, 48, 56, 60].includes(r.type)) };
    });
}

// What a build needs to know of an area (facts.mjs).
export function getFacts(world, slice) {
    const { w, s } = findSlice(world, slice);
    return kept(join(CACHE, "facts", `${world}-${slice}.v${VERSION.facts}.json`), () => { const set = game(), sl = scenario(set, w.tag).slices.find(x => x.slice === slice); return facts(set, w, { ...sl, name: s.name }, loadList(set, sl.blueprint)); });
}

export function getLevel(world, slice, detail = 2) {
    const { w, s } = findSlice(world, slice);
    return kept(join(CACHE, "levels", `${w.destination}-${hex(w.static).slice(2)}-${s.bubble}-${detail}.v${VERSION.level}.fgl`), () => {
        const set = game(), bubble = staticBubbles(set, w.static)[s.bubble];
        return writeLevel(level(set, bubble, { detail }), { name: s.name });
    });
}

export function getModel(template) {
    return kept(join(CACHE, "models", `${hex(template).slice(2)}.v${VERSION.model}.fgl`), () => {
        const m = modelOf(game(), template, { detail: 1 });
        if (!m) throw new Error(`${hex(template)} has no model.`);
        return writeLevel(m, { template });
    });
}

// Makes a creation playable (build.mjs).
export function buildCreation(creation, tell = () => {}) {
    const set = game();
    return build(creation, { set, find: findSlice, facts: (w, s) => JSON.parse(getFacts(w, s)), list: root => loadList(set, root), enemies: getCatalog().enemies, texts: () => texts(set, CACHE) }, tell);
}

const jobs = { build: (a, tell) => { let n = 0; return buildCreation(a.creation, what => tell(++n, 3, what)); },
    catalog: (a, tell) => getCatalog(tell), place: a => getPlace(a.world, a.slice), facts: a => getFacts(a.world, a.slice), level: a => getLevel(a.world, a.slice, a.detail), model: a => getModel(a.template), texts: a => search(texts(game(), CACHE), String(a.find ?? "")) };
if (!isMainThread && parentPort) parentPort.on("message", ({ id, job, args }) => {
    try {
        const result = jobs[job](args ?? {}, (done, of, what) => parentPort.postMessage({ id, progress: { done, of, what } }));
        parentPort.postMessage({ id, result });
    } catch (e) { parentPort.postMessage({ id, error: e.message }); }
});
