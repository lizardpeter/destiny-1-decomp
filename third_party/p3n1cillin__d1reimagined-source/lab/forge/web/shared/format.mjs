// SPDX-License-Identifier: GPL-2.0-or-later
// What a Forge creation is: the things in it, the steps of its story, its rules, and what has to be right before it
// can be played. Used by the editor page and by the server, so both mean the same.
import { ITEMS } from "./items.mjs";
export const FORMAT = 1;

export const KINDS = {
    mission: { name: "Mission", about: "One story, one place, up to three Guardians." },
    raid: { name: "Raid", about: "Several encounters in a row, each with its own checkpoint." },
    crucible: { name: "Crucible map", about: "Team spawns, zones, ammo and cover on a map of your choice." },
    mode: { name: "Game mode", about: "Your own rules: one against all, points, lives, rounds and scripts." },
};
// Players against players: on a Crucible map, run by the match host. Everything else is run by the story's scripts.
export const versus = c => c.kind === "crucible" || Boolean(c.versus);

// ---- things

export const THINGS = {
    squad: { name: "Enemies", one: "squad" }, prop: { name: "Props", one: "prop" }, zone: { name: "Trigger zones", one: "zone" }, marker: { name: "Markers", one: "marker" },
    device: { name: "Things to use", one: "device" }, start: { name: "Start and checkpoints", one: "start" },
    spawn: { name: "Player spawns", one: "spawn" }, capture: { name: "Capture zones", one: "capture zone" }, ammo: { name: "Ammo crates", one: "ammo crate" }, relic: { name: "Relics and vehicles", one: "relic" },
};
export const BEHAVIOURS = {
    fight: { name: "Fight from here", about: "They use the cover around their spot and push when they see you." },
    guard: { name: "Hold this spot", about: "They stay where you put them." },
};
// How strong the enemies are: as in which of the versions the game has of this place.
export const LEVELS = { easy: "Easy", normal: "Normal", hard: "Hard" };
export const TEAMS = { 0: "Any team", 1: "Alpha", 2: "Bravo" };
export const LETTERS = ["A", "B", "C"];
// What a match is played as: `base` is the mode of the project's match host, `menu` what to pick in the game's Private Match.
export const MODES = {
    clash: { name: "Clash", about: "Two teams, kills count.", base: "clash", menu: "Clash", teams: 2, side: 6, score: 10000, minutes: 12, points: { kill: 100 } },
    rumble: { name: "Rumble", about: "Everyone for themselves.", base: "rumble", menu: "Rumble", teams: 0, score: 2000, minutes: 10, points: { kill: 100 } },
    elimination: { name: "Elimination", about: "Rounds. Nobody comes back until the round is over, but teammates can revive.", base: "elimination", menu: "Elimination", teams: 2, side: 6, score: 0, rounds: 5, minutes: 2, points: { kill: 100 } },
    skirmish: { name: "Skirmish", about: "Kills count, and teammates can revive.", base: "skirmish", menu: "Skirmish", teams: 2, side: 6, score: 5000, minutes: 10, points: { kill: 100 } },
    control: { name: "Control", about: "Two teams hold the zones, and kills count too.", base: "control", menu: "Control", teams: 2, side: 6, zones: 3, score: 15000, minutes: 12, points: { kill: 100, zone: 200 } },
};
export const POINTS = { kill: "For a kill", assist: "For an assist", zone: "For taking a zone", revive: "For reviving a teammate", fall: "For dying" };
export const newMatch = mode => { const m = MODES[mode]; return { mode, score: m.score, minutes: m.minutes, ...(m.rounds ? { rounds: m.rounds } : {}), points: { ...m.points } }; };
// The two sides of a match: a name of their own, how many play there and what they are told when it begins.
export const SIDES = [1, 2];
export const sidesOf = c => (MODES[c.match?.mode]?.teams === 2 ? SIDES.map(team => { const s = c.match.sides?.[team] ?? {}; return { team, lobby: TEAMS[team], name: s.name?.trim() || TEAMS[team], players: s.players || 0, words: s.words?.trim() ?? "", own: Boolean(s.name?.trim() || s.players || s.words?.trim()) }; }) : []);
// How a game mode of one team against the game is won and lost.
export const newRules = () => ({ score: 100, minutes: 10, lives: 0, end: "lose" });

let counter = 0;
export const newId = prefix => `${prefix}${Date.now().toString(36).slice(-5)}${(counter = (counter + 1) % 1296).toString(36).padStart(2, "0")}`;
export const slug = text => (String(text).toLowerCase().normalize("NFKD").replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 40) || "creation");
export const clone = v => JSON.parse(JSON.stringify(v));

export function newCreation(kind, world, area, title, more = {}) {
    const c = { forge: FORMAT, build: 56578, id: `${slug(title)}-${Date.now().toString(36).slice(-4)}`, kind, title, author: "", about: "", world, areas: [area], things: [], steps: [], rules: [] };
    if (kind === "crucible") c.match = newMatch("clash");
    if (kind === "mode") { c.versus = Boolean(more.versus); c.match = c.versus ? newMatch("clash") : newRules(); }
    return c;
}

// ---- steps and what they can do

export const STEPS = {
    reach: { name: "Go somewhere", about: "Ends when a Guardian is in a zone.", needs: "zone" },
    defeat: { name: "Defeat enemies", about: "Squads come in waves. Ends when all are dead.", needs: "squads" },
    hold: { name: "Hold out", about: "Squads keep coming until the clock runs out.", needs: "squads" },
    boss: { name: "Boss fight", about: "One squad is the boss, others help. Ends when the boss is dead.", needs: "squads" },
    use: { name: "Use something", about: "Ends when a Guardian uses a device.", needs: "device" },
    wait: { name: "Wait", about: "Ends after a time, for talk or a breather.", needs: null },
};
export const newStep = kind => ({ id: newId("s"), kind, title: { reach: "Move ahead", defeat: "Clear the area", hold: "Hold the line", boss: "Bring it down", use: "Use the device", wait: "Listen" }[kind],
    ...(kind === "defeat" ? { waves: [[]], left: 0 } : kind === "hold" ? { waves: [[]], seconds: 60 } : kind === "boss" ? { boss: null, waves: [[]] } : kind === "wait" ? { seconds: 5 } : kind === "reach" ? { zone: null } : { device: null }),
    checkpoint: null, say: [], begin: [], end: [] });

export const EVENTS = {
    enter: { name: "A Guardian enters a zone", takes: ["zone"] }, dead: { name: "A squad is dead", takes: ["squad"] }, left: { name: "Few of a squad are left", takes: ["squad", "count"] },
    begin: { name: "A step begins", takes: ["step"] }, end: { name: "A step ends", takes: ["step"] }, used: { name: "A device is used", takes: ["device"] },
    inside: { name: "Every second someone stands in a zone", takes: ["zone"] }, time: { name: "Some time has passed", takes: ["seconds"] }, death: { name: "A Guardian dies", takes: [] },
    points: { name: "The points reach a number", takes: ["count"], mode: true },
};
export const ACTIONS = {
    spawn: { name: "Bring in a squad", takes: ["squad"] }, remove: { name: "Take a squad away", takes: ["squad"] }, say: { name: "Say a line", takes: ["who", "text", "seconds"] },
    scene: { name: "Play a scene of the level", takes: ["scene"] }, checkpoint: { name: "Set the checkpoint", takes: ["start"] }, wait: { name: "Wait", takes: ["seconds"] },
    show: { name: "Bring out a device or relic", takes: ["device"] }, hide: { name: "Put a device or relic away", takes: ["device"] }, big: { name: "Show large words", takes: ["text"] },
    points: { name: "Give points", takes: ["amount"], mode: true }, win: { name: "Win", takes: [], mode: true }, lose: { name: "Lose", takes: [], mode: true },
};
export const newRule = () => ({ id: newId("r"), when: { event: "enter", zone: null }, again: false, then: [{ do: "spawn", squad: null }] });

export const waveSquads = s => (s.waves ?? []).flat();
export const bodies = t => (t.members ?? []).reduce((n, m) => n + (m.count || 0), 0);
export const thing = (c, id) => c.things.find(t => t.id === id);
export const thingsOf = (c, type) => c.things.filter(t => t.type === type);

// Every place a thing is named in the story: [{ where, step?, rule? }].
export function usesOf(c, id) {
    const out = [];
    for (const s of c.steps ?? []) {
        if (waveSquads(s).includes(id) || [s.zone, s.device, s.boss, s.checkpoint].includes(id)) out.push({ step: s.id });
        else if ([...(s.begin ?? []), ...(s.end ?? [])].some(a => [a.squad, a.device, a.start].includes(id))) out.push({ step: s.id });
    }
    for (const r of c.rules ?? []) if ([r.when.zone, r.when.squad, r.when.device].includes(id) || r.then.some(a => [a.squad, a.device, a.start].includes(id))) out.push({ rule: r.id });
    return out;
}
// Takes a thing (or step) that is gone out of the story.
export function forget(c, id) {
    for (const s of c.steps ?? []) {
        if (s.waves) s.waves = s.waves.map(w => w.filter(x => x !== id));
        for (const k of ["zone", "device", "boss", "checkpoint"]) if (s[k] === id) s[k] = null;
        for (const k of ["begin", "end"]) s[k] = (s[k] ?? []).filter(a => ![a.squad, a.device, a.start].includes(id));
    }
    for (const r of c.rules ?? []) {
        for (const k of ["zone", "squad", "device", "step"]) if (r.when[k] === id) r.when[k] = null;
        r.then = r.then.filter(a => ![a.squad, a.device, a.start].includes(id));
    }
}

// ---- turning
export const yawOf = q => Math.atan2(2 * (q[3] * q[2] + q[0] * q[1]), 1 - 2 * (q[1] * q[1] + q[2] * q[2]));
export const quaternion = yaw => [0, 0, Math.sin(yaw / 2), Math.cos(yaw / 2)];

// Where each body of a squad stands: its own points where the maker set them, else rows around the squad's place.
export function formation(t) {
    const n = bodies(t), yaw = ((t.yaw ?? 0) * Math.PI) / 180, gap = t.spread ?? 2, out = [];
    if (t.points?.length) for (let i = 0; i < n; i++) { const p = t.points[i % t.points.length]; out.push([p[0], p[1], p[2], p[3] ?? t.yaw ?? 0]); }
    else {
        const wide = Math.max(1, Math.ceil(Math.sqrt(n * 1.6)));
        for (let i = 0; i < n; i++) {
            const row = Math.floor(i / wide), inRow = Math.min(wide, n - row * wide), x = -row * gap + (Math.ceil(n / wide) - 1) * gap / 2, y = ((i % wide) - (inRow - 1) / 2) * gap;
            out.push([t.position[0] + x * Math.cos(yaw) - y * Math.sin(yaw), t.position[1] + x * Math.sin(yaw) + y * Math.cos(yaw), t.ground?.[i] ?? t.position[2], t.yaw ?? 0]);
        }
    }
    return out;
}
// Which member each body is, in the order of formation().
export const bodyMembers = t => (t.members ?? []).flatMap((m, i) => Array(Math.max(0, m.count || 0)).fill(i));

export function inZone(z, p) {
    const yaw = (-(z.yaw ?? 0) * Math.PI) / 180, dx = p[0] - z.position[0], dy = p[1] - z.position[1], dz = p[2] - z.position[2];
    if (dz < -0.5 || dz > z.size[2]) return false;
    if (z.shape === "cylinder") return Math.hypot(dx, dy) <= z.size[0] / 2;
    const x = dx * Math.cos(yaw) - dy * Math.sin(yaw), y = dx * Math.sin(yaw) + dy * Math.cos(yaw);
    return Math.abs(x) <= z.size[0] / 2 && Math.abs(y) <= z.size[1] / 2;
}

// ---- the names a script uses

export const wordOf = t => String(t.name || t.type).toLowerCase().normalize("NFKD").replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "").replace(/^(\d)/, "_$1") || t.type;

// The names a script can use for the things of an area: Map(word -> thing). Two things of one name get numbers.
export function wordsOf(c, area) {
    const out = new Map();
    for (const t of c.things) if (t.area === area && ["squad", "zone", "device", "start"].includes(t.type)) { const w = wordOf(t); let k = w, n = 2; while (out.has(k)) k = `${w}_${n++}`; out.set(k, t); }
    return out;
}
// ---- is it ready?

export const LIMITS = { squad: 16, alive: 28, kindsInSquad: 6, props: 240, text: 180, mapRelics: 7, relics: 4, script: 20000, names: 200, name: 120 };
const plural = (n, one) => `${n} ${one}${n === 1 ? "" : "s"}`;

// What stands in the way ("stop") and what to know about ("note"): [{ level, text, thing?, step?, rule? }]. `place` is what
// the level offers (from /api/place), when it is known.
export function check(c, places = {}) {
    const out = [], stop = (text, at = {}) => out.push({ level: "stop", text, ...at }), note = (text, at = {}) => out.push({ level: "note", text, ...at });
    const named = t => t.name || THINGS[t.type]?.one || "thing", byArea = new Map(c.areas.map(a => [a.slice, c.things.filter(t => t.area === a.slice)]));
    if (!c.title?.trim()) stop("Give it a title.");
    const renamed = c.names ?? [];
    if (renamed.length > LIMITS.names) stop(`${renamed.length} names of the game are changed. Up to ${LIMITS.names} can be.`);
    for (const n of renamed) {
        if (!n.to?.trim()) stop(`Say what "${n.from.trim()}" is called now, or take that line away.`);
        else if (n.to.length > LIMITS.name) stop(`The new name for "${n.from.trim()}" is longer than ${LIMITS.name} letters.`);
        else if (/[^\x20-\x7e\xa1-\xff]/.test(n.to)) stop(`"${n.to.trim()}" has a letter the game may not have. Use plain Latin letters.`);
    }
    for (const a of c.areas) {
        const place = places[a.slice], here = byArea.get(a.slice), squads = here.filter(t => t.type === "squad");
        if (!place) continue;
        const rows = place.room?.squads ?? 0, kinds = squads.reduce((n, t) => n + (t.members ?? []).length, 0), relics = here.filter(t => t.type === "relic").length;
        if (!versus(c) && kinds > rows) stop(`${a.name.trim()} has room for ${rows} squads of one kind each, and there are ${kinds}. Take some away, or fewer kinds of enemies in a squad.`);
        if (!versus(c) && relics > Math.min(LIMITS.relics, place.room?.items ?? 0)) stop(`${a.name.trim()} has room for ${Math.min(LIMITS.relics, place.room?.items ?? 0)} relics and vehicles, and there are ${relics}.`);
        if (!versus(c) && (c.steps ?? []).length > (place.room?.goals ?? 99)) note(`The game can show ${place.room.goals} objectives here. The steps after that are shown by Forge itself.`);
        if (here.filter(t => t.type === "prop").length > LIMITS.props) stop(`${a.name} has more than ${LIMITS.props} props.`);
    }
    for (const t of c.things) {
        if (!c.areas.some(a => a.slice === t.area)) stop(`${named(t)} stands in an area that is not part of this creation.`, { thing: t.id });
        if (t.type === "squad") {
            const n = bodies(t);
            if (!n) stop(`${named(t)} has nobody in it.`, { thing: t.id });
            if (n > LIMITS.squad) stop(`${named(t)} has ${n} bodies. A squad holds ${LIMITS.squad}.`, { thing: t.id });
            if ((t.members ?? []).length > LIMITS.kindsInSquad) stop(`${named(t)} mixes more than ${LIMITS.kindsInSquad} kinds of enemies.`, { thing: t.id });
            if (!versus(c) && !usesOf(c, t.id).length && !c.script?.trim()) note(`${named(t)} never comes in: no step or rule brings it.`, { thing: t.id });
        }
    }
    if (versus(c)) {
        const spawns = thingsOf(c, "spawn"), mode = MODES[c.match?.mode], back = spawns.filter(s => !s.team).length, relics = thingsOf(c, "relic").length;
        if (!mode) stop("Pick what the match is played as.");
        if (back && back < 6) note(`Players come back in only ${plural(back, "place")}. Eight or more keep them from being waited for.`);
        if (mode?.teams === 2) { const a = spawns.some(s => s.team === 1), b = spawns.some(s => s.team === 2); if (a !== b) note(`Only ${a ? "Alpha" : "Bravo"} has a place of its own to begin. The other team begins where the map has it.`); }
        if (relics > LIMITS.mapRelics) stop(`A Crucible map has room for ${LIMITS.mapRelics} relics and vehicles, and there are ${relics}.`);
        for (const [kind, most] of [["special", 4], ["heavy", 2]]) if (thingsOf(c, "ammo").filter(a => a.ammo === kind).length > most) note(`Maps have up to ${most} ${kind} ammo crates. The ones beyond that stay out.`);
        if (mode && !mode.rounds && !(c.match.score > 0) && !(c.match.minutes > 0)) stop("Nothing ends this match. Give it a score to win or a time.");
        return out;
    }
    if (c.kind === "mode") {
        const m = c.match ?? {}, acts = [...c.rules.flatMap(r => r.then), ...c.steps.flatMap(s => [...(s.begin ?? []), ...(s.end ?? [])])].map(a => a.do), own = /\b(win|lose)\s*\(/.test(c.script ?? "");
        if (!(m.score > 0) && !(m.minutes > 0) && !(m.lives > 0) && !c.steps.length && !acts.includes("win") && !acts.includes("lose") && !own) stop("Nothing ends this game mode. Give it points to win, a time, lives, or a step.");
        if (m.score > 0 && !acts.includes("points") && !c.things.some(t => t.type === "squad" && t.worth > 0) && !/add_points\s*\(/.test(c.script ?? "")) stop("Nothing gives points. Say what a squad is worth, or add a rule that gives points.");
    }
    if (!c.things.some(t => t.type === "start")) note("There is no start yet, so Guardians come in where the level puts them.");
    if (!c.steps?.length && c.kind !== "mode") stop("The story has no steps yet. Add one below.");
    let last;
    for (const s of c.steps ?? []) {
        const at = { step: s.id }, name = s.title || STEPS[s.kind]?.name;
        if (!STEPS[s.kind]) { stop(`${name} is a kind of step this version does not know.`, at); continue; }
        if (s.kind === "reach" && !thing(c, s.zone)) stop(`"${name}" needs a zone to go to.`, at);
        if (s.kind === "use" && !thing(c, s.device)) stop(`"${name}" needs a device to use.`, at);
        if (["defeat", "hold"].includes(s.kind) && !waveSquads(s).length) stop(`"${name}" needs at least one squad.`, at);
        if (s.kind === "boss" && !thing(c, s.boss)) stop(`"${name}" needs a boss.`, at);
        if (["hold", "wait"].includes(s.kind) && !(s.seconds > 0)) stop(`"${name}" needs a time.`, at);
        for (const w of s.waves ?? []) { const n = w.reduce((k, id) => k + bodies(thing(c, id) ?? {}), 0); if (n > LIMITS.alive) note(`A wave of "${name}" brings ${n} enemies at once. The game starts to drop bodies above about ${LIMITS.alive}.`, at); }
        for (const l of s.say ?? []) if ((l.text ?? "").length > LIMITS.text) stop(`A line in "${name}" is longer than ${LIMITS.text} letters.`, at);
        if (s.checkpoint) last = s.checkpoint;
    }
    if (c.kind === "raid" && !(c.steps ?? []).some(s => s.checkpoint)) note("A raid without checkpoints starts over when everyone falls. Give each encounter one.");
    for (const r of c.rules ?? []) {
        const at = { rule: r.id }, e = EVENTS[r.when.event];
        if (!e) { stop("A rule waits for something this version does not know.", at); continue; }
        if (e.mode && c.kind !== "mode") { stop(`The rule "${e.name.toLowerCase()}" works in game modes only.`, at); continue; }
        for (const k of e.takes) if (!["count", "seconds"].includes(k) && !r.when[k]) stop(`The rule "${e.name.toLowerCase()}" does not say which ${k}.`, at);
        if (!r.then.length) note(`The rule "${e.name.toLowerCase()}" does nothing.`, at);
        for (const a of r.then) if (ACTIONS[a.do]?.mode && c.kind !== "mode") note(`"${ACTIONS[a.do].name}" does nothing outside a game mode.`, at);
        for (const a of r.then) for (const k of ACTIONS[a.do]?.takes ?? []) if (["squad", "device", "start", "scene"].includes(k) && !a[k]) stop(`A rule should ${ACTIONS[a.do].name.toLowerCase()}, but does not say which.`, at);
    }
    return out;
}
