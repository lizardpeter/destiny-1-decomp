// SPDX-License-Identifier: GPL-2.0-or-later
// Makes a creation playable. Everything goes into one folder of its own on this PC, outside the mod folder, and is
// written again at every start:
//
//   scripts/   the story in the game's own script language        plan.json      what the relay has to know
//   bundles/   the rows those scripts name                        activities.txt the one activity the session plays
//   worlds/    the project's world tables with this start         patch.xml      the project's client patch and one line
//   game/      a link to the game's folder, and beside it the few package files that are different
//
// The game's folder itself is never written to: the emulator looks into "<game folder>-mods" first, and the game folder
// it is started with is the link.
import { proper } from "./creations.mjs";
import { cpSync, existsSync, lstatSync, mkdirSync, readFileSync, readlinkSync, rmSync, statSync, symlinkSync, writeFileSync } from "node:fs";
import { basename, dirname, join } from "node:path";
import { APP, FIXTURES, HOME, gameFolder, launcherSetting, readTable } from "./project.mjs";
import { scenario } from "./world.mjs";
import { staticBubbles } from "./static.mjs";
import { Changes } from "./changes.mjs";
import { content } from "./content.mjs";
import { story } from "./story.mjs";
import { putNames } from "./names.mjs";
import { mapPlan, mapTable, matchRules, putMap } from "./crucible.mjs";
import { sidesOf, versus } from "../web/shared/format.mjs";

export const playFolder = id => join(HOME, "play", proper(id));
const write = (path, text) => { mkdirSync(dirname(path), { recursive: true }); writeFileSync(path, typeof text === "string" || Buffer.isBuffer(text) ? text : JSON.stringify(text)); };
const text = path => readFileSync(path, "utf8").replace(/^\uFEFF/, "");

// What this version of the project can do, beyond what every version can. Read from its activity host: the names it knows.
let known;
export function abilities() {
    const exe = [join(APP, "bin", "servers", "d1-activity-host.exe"), join(APP, "bin", "servers", "d1-activity-host")].find(existsSync);
    if (!exe) return { respawn: false, wipe: false };
    const stamp = `${exe}:${statSync(exe).mtimeMs}`;
    if (known?.stamp !== stamp) { const b = readFileSync(exe), rows = b.includes("respawnPoint") && b.includes("D1_AH_SCRIPTS_ROWS_ACTIVITIES"); known = { stamp, respawn: rows, wipe: rows }; }
    return known;
}

// ---- which activity of the game carries the creation

const table = name => { const [head, ...rows] = readTable(join(FIXTURES, "worlds", name)); return rows.map(r => Object.fromEntries(head.map((k, i) => [k, r[i]]))); };

// The activity of the world a creation is played as. Enemies are as strong as that activity makes them: "easy" takes the
// lowest level there is, "hard" the highest, anything else the one nearest to a grown Guardian's, always with as few of
// the game's own modifiers as can be had.
export function activityFor(world, how) {
    const rows = new Map(text(join(FIXTURES, "scripts", "activities.txt")).split(/\r?\n/).filter(l => /^\d+ /.test(l)).map(l => [l.split(" ")[0], l])), all = table("activities.tsv").filter(a => a.world === world && rows.has(a.index));
    if (!all.length) return undefined;
    const levels = new Map();
    try { for (const a of JSON.parse(text(join(FIXTURES, "activities", "catalog.json"))).activities) levels.set(a.hash >>> 0, { level: a.level, skulls: a.skulls?.length ?? 0 }); } catch { /* an older version keeps no levels */ }
    // Story missions have no level in the project's tables: their versions stand in the order of their strength.
    const of = a => levels.get(Number(a.hash)) ?? { level: 0, skulls: 0 }, list = all.map(a => ({ ...a, index: Number(a.index), ...of(a), row: rows.get(a.index) })).sort((a, b) => a.index - b.index), known = list.some(a => a.level);
    if (!known) return how === "hard" ? list.at(-1) : list[0];
    const by = f => [...list].sort((a, b) => f(a) - f(b) || a.skulls - b.skulls || a.index - b.index)[0], few = Math.min(...list.map(a => a.skulls));
    return how === "easy" ? by(a => a.level) : how === "hard" ? by(a => -a.level) : by(a => (a.skulls - few) * 100 + Math.abs(a.level - 40));
}

// The worlds whose scripts the project starts: the ones that can carry a story.
export function storyWorlds() {
    try { const rows = new Set(text(join(FIXTURES, "scripts", "activities.txt")).split(/\r?\n/).map(l => /^(\d+) /.exec(l)?.[1]).filter(Boolean)); return new Set(table("activities.tsv").filter(a => rows.has(a.index)).map(a => a.world)); } catch { return new Set(); }
}

// Every name the server may send for the place the players come in at (the client looks its starting points up by it).
export function startNames(world, slice, phases = []) {
    try { return readTable(join(FIXTURES, "worlds", "spawn-transitions.tsv")).filter(r => r[0] === world && (r[1] === "start" || r[1] === String(slice) || phases.some(p => r[1] === `phase:${p}`))).map(r => Number(r[2])); } catch { return []; }
}

// The project's world tables, with the activity starting in the creation's area.
export function worldTables(dir, index, slice) {
    cpSync(join(FIXTURES, "worlds"), dir, { recursive: true });
    const path = join(dir, "activities.tsv"), lines = text(path).split(/\r?\n/), head = lines.find(l => l && !l.startsWith("#")).split("\t"), at = k => head.indexOf(k);
    writeFileSync(path, lines.map(l => {
        const f = l.split("\t");
        if (f[0] !== String(index)) return l;
        f[at("start_region")] = String(slice); f[at("start_public")] = "0"; f[at("private_start")] = String(slice);
        if (at("start_source") >= 0) f[at("start_source")] = "forge";
        return f.join("\t");
    }).join("\n"));
}

// ---- the game's folder, seen with our package files in front of its own

// The client checks a package's signature. This line answers yes for every package (0xD9340 of build 56578, whose only
// caller refuses a package on 0): the project's own patch file stays as it is, the session gets a copy with the line.
const UNSIGNED = `  <Metadata Name="Forge: accept the packages made on this PC" isEnabled="true" AppVer="01.00" AppElf="eboot.bin" Author="Forge" PatchVer="1.0">
    <PatchList>
      <Line Type="bytes" Address="4D9340" Value="B001C3"/>
    </PatchList>
  </Metadata>
`;
export function clientPatch(out) {
    // "Frame rate above 30" in the launcher takes the patch with the faster clock, as the launcher itself does.
    const fast = join(APP, "ps4", "patches", "CUSA00219-56578-lab-orbit-60hz.xml"), from = (launcherSetting("D1_LAUNCHER_FPS60") || "0") !== "0" && existsSync(fast) ? fast : join(APP, "ps4", "patches", "CUSA00219-56578-lab-orbit.xml"), xml = text(from), at = xml.lastIndexOf("</Patch>");
    if (at < 0) throw new Error("The project's client patch has another form than this version of Forge knows.");
    write(out, xml.slice(0, at) + UNSIGNED + xml.slice(at));
}

// Links `dir`/<name of the game folder> to the game folder. Returns the link. Any folder beside the game that holds a
// part of it (an update that was dumped by itself) is linked under the same name.
export function linkGame(dir) {
    const game = gameFolder(), link = join(dir, basename(game));
    mkdirSync(dir, { recursive: true });
    for (const suffix of ["", "-UPDATE", "-patch"]) {
        const to = game + suffix, at = link + suffix;
        let now;
        try { now = lstatSync(at).isSymbolicLink() ? readlinkSync(at) : ""; } catch { now = undefined; }
        if (!existsSync(to)) { if (now) rmSync(at); continue; }
        if (now !== undefined && now.replace(/[\\/]+$/, "") === to.replace(/[\\/]+$/, "")) continue;
        if (now) rmSync(at);
        else if (now === "") throw new Error(`${at} is in the way.`);
        symlinkSync(to, at, "junction");
    }
    return link;
}
const modsOf = link => `${link}-mods`;

// ---- all of it

// tools: { set, find(world, slice) -> { w, s }, facts(world, slice), list(root), enemies, texts() }. Returns what the session needs.
export const build = (c, tools, tell = () => {}) => (versus(c) ? buildMap : buildStory)(c, tools, tell);

function buildStory(c, tools, tell) {
    const dir = playFolder(c.id), area = c.areas[0], { w } = tools.find(c.world, area.slice), act = activityFor(c.world, c.level), can = abilities();
    if (!act) throw new Error(`${w.title} cannot carry a story: no activity of the game plays there with scripts.`);
    tell("Reading the area");
    const facts = tools.facts(c.world, area.slice);
    tell("Writing the story");
    const told = story(c, facts, can);
    for (const part of ["scripts", "bundles", "worlds"]) rmSync(join(dir, part), { recursive: true, force: true });
    for (const [path, body] of Object.entries(told.files)) write(join(dir, "scripts", path), body);
    write(join(dir, "bundles", `${c.world}.json`), { build: "56578", world: c.world, bundles: told.bundles, slices: [] });
    write(join(dir, "plan.json"), told.plan);
    write(join(dir, "creation.json"), c);
    const row = act.row.split(" ").filter(t => !/^(start|regions|next|map|bundles)=/.test(t));
    write(join(dir, "activities.txt"), `${[...row.slice(0, 4), `start=${area.slice}`, `regions=${told.plan.phases.map((_, i) => `${i}:${area.slice}`).join(",")}`, ...row.slice(4)].join(" ")}\n`);
    worldTables(join(dir, "worlds"), act.index, area.slice);
    clientPatch(join(dir, "patch.xml"));

    tell("Putting it into the level");
    const { link, report, files } = intoGame(dir, c, tools, ch => content(ch, c, facts, told, tools.enemies, { start: startNames(c.world, area.slice, told.plan.phases), loads: loadsOf(tools) }));
    const out = { id: c.id, kind: "story", title: c.title, dir, game: link, world: c.world, slice: area.slice, activity: act.index, level: act.level, scripts: join(dir, "scripts"), can: { respawn: can.respawn, wipe: can.wipe }, report, files };
    write(join(dir, "build.json"), out);
    return out;
}

// A Crucible map or a mode on one. `c.alone`: to look around with nobody else there, from where side 1 or 2 begins.
function buildMap(c, tools, tell) {
    const dir = playFolder(c.id), area = c.areas[0], { w } = tools.find(c.world, area.slice);
    tell("Reading the map");
    const facts = tools.facts(c.world, area.slice), plan = mapPlan(c, facts);
    tell("Writing the match");
    for (const part of ["match", "rules"]) rmSync(join(dir, part), { recursive: true, force: true });
    const alone = Boolean(c.alone), rules = matchRules(join(dir, "rules"), c, { alone }), map = mapTable(join(dir, "match"), c.world, area.slice, plan.items, alone ? rules.playlist : undefined);
    write(join(dir, "creation.json"), c);
    clientPatch(join(dir, "patch.xml"));
    tell("Putting it into the map");
    const { link, report: { begin, ...report }, files } = intoGame(dir, c, tools, ch => putMap(ch, c, facts, plan, { loads: loadsOf(tools) }));
    const out = { id: c.id, kind: "match", alone, sides: sidesOf(c).filter(s => s.own && (!alone || s.team === c.alone)).map(s => ({ ...s, at: begin[s.team] })), title: c.title, map: w.title, mode: rules.mode, dir, game: link, world: c.world, slice: area.slice, activity: map.index, table: map.table, rules: join(dir, "rules"), can: {}, report, files };
    write(join(dir, "build.json"), out);
    return out;
}

// The folder the emulator is started with: the game, and in front of it the packages `put` changed.
function intoGame(dir, c, tools, put) {
    const link = linkGame(join(dir, "game")), ch = new Changes(tools.set);
    rmSync(modsOf(link), { recursive: true, force: true });
    const report = put(ch);
    if (c.names?.length) { const named = putNames(ch, c.names, tools.texts()); report.names = named.places; report.unknown = named.missing; }
    return { link, report, files: ch.write(join(modsOf(link), "packages")) };
}

// What a root of the game loads, and all that is there in an area of some world (for things that come from elsewhere).
export function loadsOf({ set, find, list }) {
    const areas = new Map();
    return { list, of(place) {
        if (!place) throw new Error("Forge cannot tell where one of the props is from. Take it out and place it again.");
        const [world, slice] = place;
        const k = `${world}:${slice}`;
        if (!areas.has(k)) { const { w } = find(world, slice), s = scenario(set, w.tag).slices.find(x => x.slice === slice); areas.set(k, new Set([s.blueprint, w.tag, staticBubbles(set, w.static)[s.staticBubble]].filter(Boolean).flatMap(r => [...list(r)]))); }
        return areas.get(k);
    } };
}
