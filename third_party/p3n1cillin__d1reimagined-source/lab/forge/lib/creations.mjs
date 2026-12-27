// SPDX-License-Identifier: GPL-2.0-or-later
// The creations on disk: one JSON file each, holding names, places and rules and nothing of the game itself, so a file
// can be given to anyone who has the game.
import { copyFileSync, existsSync, mkdirSync, readFileSync, readdirSync, renameSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { CREATIONS, SAMPLES } from "./project.mjs";

export const FORMAT = 1;
const ID = /^[a-z0-9][a-z0-9-]{0,60}$/;
// The id becomes a file and a folder name, and a creation may come from somebody else: "../.." must not get through.
export const proper = id => { if (typeof id !== "string" || !ID.test(id)) throw new Error("That creation has no proper name."); return id; };
const file = (dir, id) => join(dir, `${proper(id)}.forge.json`);
const load = path => JSON.parse(readFileSync(path, "utf8").replace(/^\uFEFF/, ""));

const brief = (c, at, sample) => ({ id: c.id, kind: c.kind, title: c.title, author: c.author ?? "", about: c.about ?? "", world: c.world, areas: c.areas, things: c.things?.length ?? 0, steps: c.steps?.length ?? 0, changed: at, sample });
export function all() {
    const out = [];
    for (const [dir, sample] of [[CREATIONS, false], [SAMPLES, true]]) {
        if (!existsSync(dir)) continue;
        for (const n of readdirSync(dir)) if (n.endsWith(".forge.json")) { try { const c = load(join(dir, n)); out.push(brief(c, c.changed ?? null, sample)); } catch { out.push({ id: n.replace(/\.forge\.json$/, ""), broken: true, sample }); } }
    }
    return out.sort((a, b) => (b.changed ?? "").localeCompare(a.changed ?? ""));
}
export const read = (id, sample) => load(file(sample ? SAMPLES : CREATIONS, id));

export function write(c) {
    if (c?.forge !== FORMAT || typeof c.title !== "string") throw new Error("That is not a Forge creation.");
    const path = file(CREATIONS, c.id);
    mkdirSync(CREATIONS, { recursive: true });
    // The version before stays beside it, for the case that a save went wrong.
    if (existsSync(path)) { mkdirSync(join(CREATIONS, "before"), { recursive: true }); copyFileSync(path, join(CREATIONS, "before", `${c.id}.forge.json`)); }
    c.changed = new Date().toISOString();
    writeFileSync(path + ".new", JSON.stringify(c, null, 1) + "\n");
    renameSync(path + ".new", path);
    return { id: c.id, changed: c.changed };
}

export function remove(id) {
    const path = file(CREATIONS, id);
    if (!existsSync(path)) return { id };
    mkdirSync(join(CREATIONS, "deleted"), { recursive: true });
    renameSync(path, join(CREATIONS, "deleted", `${id}-${Date.now()}.forge.json`));
    return { id };
}
