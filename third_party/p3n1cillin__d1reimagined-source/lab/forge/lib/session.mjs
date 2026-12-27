// SPDX-License-Identifier: GPL-2.0-or-later
// Tries a creation out: the check, the test run without the game, and the start of the game with it. One session at a
// time. A session is the project's own full-game start with a profile of ours; nothing of the project or of the player's
// saves is changed, and a session that somebody else started is never touched.
import { execFile, spawn } from "node:child_process";
import { appendFileSync, closeSync, existsSync, mkdirSync, openSync, readFileSync, readdirSync, rmSync, statSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { APP, CONFIG, HOME, MOD, TIGER, gameFolder, launcherSetting } from "./project.mjs";
import { MODES, check as formatCheck, versus } from "../web/shared/format.mjs";
import { ownGuardian, python, storeCopy } from "./guardian.mjs";
import { follow, player } from "./follow.mjs";

const PWSH = join(APP, "bin", "pwsh", process.platform === "win32" ? "pwsh.exe" : "pwsh"), LAUNCHER = join(APP, "tools", "ps4_setup", "d1-full-game.ps1"), PROFILES = join(APP, "ps4", "profiles");
const text = path => readFileSync(path, "utf8").replace(/^\uFEFF/, ""), wait = ms => new Promise(r => setTimeout(r, ms));
const RUNNING = ["shadps4", "d1-activity-host", "d1-responder", "shadnet-server"], SAY = { alive: "A Destiny session is running. Close it first, then play your creation." };

let ask, now = { phase: "idle" }, child, trial, reader;
export function open(asker) { ask = asker; return api; }

// ---- the check

async function trouble(c) {
    const places = {};
    for (const a of c.areas ?? []) places[a.slice] = JSON.parse(Buffer.from(await ask("place", { world: c.world, slice: a.slice })).toString("utf8"));
    const out = formatCheck(c, places);
    const stop = t => out.push({ level: "stop", text: t });
    try { gameFolder(); } catch (e) { stop(e.message); }
    if (!existsSync(LAUNCHER)) stop(`Project Tiger is not where Forge looks for it (${APP}). Set FORGE_APP to its folder.`);
    if (!existsSync(join(TIGER, "packages", "bullshcript", "dist"))) stop("The script engine of Project Tiger is not on this PC yet. Start Project Tiger once and play a mission, so that it fetches its parts.");
    for (const [what, p] of [["Forge's folder", MOD], ["The app's folder", APP], ["The folder for play data", HOME]]) if (/\s/.test(p)) stop(`${what} has a space in its path (${p}). The game's servers cannot start scripts from there.`);
    return out;
}

// ---- the profile

// The lines of a profile with everything it includes in their place, so that the profile works from any folder or drive.
function lines(path, seen = []) {
    if (seen.includes(path)) throw new Error(`${path} includes itself.`);
    return text(path).split(/\r?\n/).flatMap(l => {
        const m = /^\s*@include\s+(\S+)\s*$/.exec(l);
        if (!m) return [l];
        const at = [resolve(dirname(path), m[1]), resolve(dirname(path), `${m[1]}.env`), join(PROFILES, m[1])].find(existsSync);
        if (!at) throw new Error(`The project's profile ${m[1]} is missing.`);
        return lines(at, [...seen, path]);
    });
}
const settings = all => { const out = new Map(); let at; for (const l of all) { const s = /^\[(\w+)\]\s*$/.exec(l.trim()), k = /^\s*\??([A-Za-z_]\w*)=(.*)$/.exec(l); if (s) at = s[1]; else if (k && at) out.set(k[1], { section: at, value: k[2] }); } return out; };

// How the player set their emulator up in the launcher (keys, mouse, frame rate, window), without what is the launcher's own.
function playerSettings() {
    const out = new Map(), base = join(APP, "tools", "launcher", "session-base.env"), own = join(CONFIG, "launcher.env"), skip = /^D1_(LAUNCHER_|SERVERS$|RELAY_|LOCAL_RELAY|PLAYER_NAME$|DISCORD|TELEPORT$|PLAYTRACE$)/;
    try { for (const [k, v] of settings(text(base).split(/\r?\n/).filter(l => !l.trim().startsWith("@include")))) if (v.section === "emulator" && !skip.test(k)) out.set(k, v.value); } catch { /* an older version has no such file */ }
    try { for (const l of text(own).split(/\r?\n/)) { const m = /^\s*(D1_[A-Z0-9_]+)\s*=\s*(.*?)\s*$/.exec(l); if (m && !skip.test(m[1]) && !(m[1] === "D1_FPS" && !m[2])) out.set(m[1], m[2]); } } catch { /* never changed a setting */ }
    // The captions are a window of their own over the game, and nothing can stand over an exclusive full screen.
    if (out.get("D1_FULLSCREEN") === "exclusive") out.set("D1_FULLSCREEN", "borderless");
    return out;
}

// A Guardian of the project's own fixtures, level 40 with gear, who has never played: at the first sign-in the game
// starts activity 164 for them, and the host puts the creation in its place.
const LOANER = { D1_STORE: "0", D1_STORE_DIR: "", D1_STORE_PLAYER: "", D1_STORE_CONTROL: "", D1_CREATE_IF_NEW: "0",
    D1_PROFILE_FILE: "${FIXTURES}/characters/grants/profile-mission-gear-th.bin", D1_INVENTORY: "${FIXTURES}/characters/inventory-mission-gear",
    D1_ROSTER_DIR: "${FIXTURES}/characters/roster-mission-gear", D1_LOOT_GRANT_ROSTER: "${FIXTURES}/characters/roster-mission-gear",
    D1_LOOT_GRANT: "0x827dbaf0=0xd100000000000401:${FIXTURES}/characters/grants/khvostov-3598.bin|${FIXTURES}/characters/grants/profile-mission-gear-th.bin", D1_LOOT_GRANT_AT_SIGNIN: "0x827dbaf0" };
const FIRST = 164;

export function profile(b, session, guardian) {
    const match = b.kind === "match", base = lines(match ? join(APP, "tools", "launcher", "session-base.env") : join(PROFILES, "full-game.env")), has = settings(base), out = [...base, "", `# ---- Forge: ${b.title.replace(/[^\x20-\x7e]/g, " ")}`];
    const put = (section, all) => { out.push(`[${section}]`); for (const [k, v] of Object.entries(all)) out.push(`${k}=${v}`); out.push(""); };
    // A setting that only some versions of the project have: taken where the program knows it, else left out.
    const maybe = all => Object.fromEntries(Object.entries(all).map(([k, v]) => [`?${k}`, v])), blank = names => Object.fromEntries(names.filter(k => has.has(k)).map(k => [k, ""]));
    put("launch", { HOSTED: "0", OPERATOR_INPUT: "1", NODE: "", TIGER, CLIENT_PATCH: join(b.dir, "patch.xml") });
    if (match) {
        // The project's own orbit session; only the map, its rows and the rules of the match are ours.
        put("server", { ...(guardian ?? { D1_STORE: "0", D1_STORE_DIR: "", D1_STORE_PLAYER: "", D1_STORE_CONTROL: "", D1_CREATE_IF_NEW: "0" }), D1_AH_CRUCIBLE: "1", D1_AH_CRUCIBLE_ACTIVITIES: b.table, D1_AH_ACTIVITY_FRAMEWORK: b.rules });
        put("emulator", { ...maybe(Object.fromEntries(playerSettings())), "?D1_DISCORD": "0", "?D1_PLAYTRACE": join(session, "playtrace.txt") });
        return out.join("\n") + "\n";
    }
    put("server", { ...(guardian ?? LOANER), D1_AH_ACTIVITY_REMAP: `${FIRST}:${b.activity}`, D1_AH_WORLDS: join(b.dir, "worlds"), ...blank(["D1_AH_UNARMED_UNTIL_PHASE", "D1_AH_SCRIPTS_ASSIST", "D1_AH_SCRIPTS_ASSIST_KINDS"]),
        D1_AH_TEAM0_ACTIVITIES: "", D1_AH_SCRIPTS: "1", D1_AH_SCRIPTS_SIDECAR: `node ${join(MOD, "lib", "sidecar.mjs")}`, D1_AH_SCRIPTS_ACTIVITIES: join(b.dir, "activities.txt"),
        ...(b.can.respawn ? maybe({ D1_AH_SCRIPTS_ROWS_ACTIVITIES: b.activity, D1_AH_SCRIPTS_SQUAD_GENERATION: "1", D1_AH_SCRIPTS_HOP_ONS: "1", D1_AH_SCRIPTS_OBJECT_STATES: "1", D1_AH_HARD_WIPE: b.wipe ? "1" : "" }) : {}) });
    put("sidecar", { D1_SCRIPTS_DIR_FOR: `${b.world}=${b.scripts}`, D1_BUNDLES_DIR: join(b.dir, "bundles"),
        ...blank(["D1_SCRIPTS_DIR", "D1_SCRIPT_ASSIST_SECONDS", "D1_SCRIPT_ASSIST_KINDS", "D1_SCRIPTS_KNOWN_ORDERS", "D1_SCRIPTS_NEAREST_ORDERS", "D1_SCRIPTS_DEFAULT_TASK", "D1_SCRIPTS_DEFAULT_OBJECTIVE"]) });
    put("emulator", { ...maybe(Object.fromEntries(playerSettings())), "?D1_DISCORD": "0", "?D1_PLAYTRACE": join(session, "playtrace.txt") });
    return out.join("\n") + "\n";
}

// The environment of a session: where things are, and nothing a shell or another mod left behind.
export function environment(b, session) {
    const keep = new Set(["D1_ROOT", "D1_STAGING", "D1_MANIFEST", "D1_EBOOT", "D1_PATHS_CONFIG", "D1_SHADPS4", "D1_SERVER_BIN"]), env = {};
    for (const [k, v] of Object.entries(process.env)) if (!k.toUpperCase().startsWith("D1_") && !k.startsWith("FORGE_") || keep.has(k.toUpperCase())) env[k] = v;
    const path = Object.keys(env).find(k => k.toUpperCase() === "PATH") ?? "PATH", more = [dirname(PWSH), dirname(process.execPath)];
    env[path] = [...more, env[path] ?? ""].join(process.platform === "win32" ? ";" : ":");
    // The name the player signs in with, as in a session of the launcher on this PC.
    const name = launcherSetting("D1_PLAYER_NAME");
    if (/^[A-Za-z0-9_-]{3,16}$/.test(name ?? "")) env.D1_PLAYER_NAME = name;
    return { ...env, D1_GAME: b.game, D1_TIGER_DIR: TIGER, ...(b.kind === "match" ? {} : { D1_BUNDLES_DIR: join(b.dir, "bundles") }), FORGE_APP: APP, FORGE_HOME: HOME, FORGE_PLAY: b.dir, FORGE_SESSION: session };
}

// ---- programs

export function alive() {
    if (process.platform !== "win32") return new Promise((done, fail) => execFile("ps", ["-A", "-o", "comm="], { maxBuffer: 8e6 }, (e, out) => e ? fail(new Error("Forge cannot see which programs are running, so it does not start the game."))
        : done([...new Set(out.split("\n").map(l => l.trim().split("/").at(-1).toLowerCase()).filter(n => RUNNING.some(r => r.startsWith(n) && n.length >= 7 || n.startsWith(r))))])));
    return new Promise((done, fail) => execFile("tasklist.exe", ["/FO", "CSV", "/NH"], { windowsHide: true, maxBuffer: 8e6 }, (e, out) => e ? fail(new Error("Forge cannot see which programs are running, so it does not start the game.")) : done([...new Set(out.split(/\r?\n/).map(l => /^"([^"]+)"/.exec(l)?.[1].toLowerCase().replace(/\.exe$/, "")).filter(n => RUNNING.includes(n)))])));
}
const run_ = (cmd, args, options) => new Promise((done, fail) => { const p = spawn(cmd, args, { windowsHide: true, ...options }); let out = "", err = ""; p.stdout?.on("data", b => (out += b)); p.stderr?.on("data", b => (err += b)); p.on("error", fail); p.on("exit", code => done({ code, out, err })); });

// The project's own dry run says what is missing before anything starts.
async function preflight(b, session, env) {
    const args = ["-NoProfile", "-File", LAUNCHER, "-Profile", join(session, "launch.env"), "-Name", `forge-${b.id}`.slice(0, 60), "-NoBuild", "-RunRoot", join(HOME, "runs")];
    const r = await run_(PWSH, [...args, "-DryRun", "-Json"], { cwd: APP, env }), at = r.out.indexOf("{");
    let plan;
    try { plan = JSON.parse(r.out.slice(at)); } catch { throw new Error(`Project Tiger's own check did not answer. ${r.err.trim().split("\n").slice(0, 3).join(" ")}`); }
    if (!plan.ready) throw new Error(`Project Tiger is not ready to start: ${plan.problems.join("; ")}`);
    const at2 = k => plan.knobs.find(x => x.key === k && x.state !== "dropped")?.value;
    if (b.kind === "match" ? at2("D1_AH_CRUCIBLE_ACTIVITIES") !== b.table : at2("D1_AH_SCRIPTS_ACTIVITIES") !== join(b.dir, "activities.txt") || !String(at2("D1_AH_SCRIPTS_SIDECAR")).includes("sidecar.mjs")) throw new Error("This version of Project Tiger did not take Forge's settings, so nothing was started.");
    return { args, warnings: plan.warnings, emulator: plan.emulator };
}

// ---- the test run and the session

const step = (phase, message, more = {}) => { now = { ...now, phase, message, ...more }; };
const failed = e => { step("failed", e.message ?? String(e)); };
const fresh = c => ({ phase: "building", message: "Reading the area", id: c.id, title: c.title, started: Date.now(), events: [] });
const busy = () => ["building", "checking", "starting", "running", "closing", "testing"].includes(now.phase);

async function make(c) {
    const bad = (await trouble(c)).filter(x => x.level === "stop");
    if (bad.length) throw new Error(bad[0].text);
    return ask("build", { creation: c });
}

async function test(c) {
    if (versus(c)) throw new Error("A match needs real players, so there is no test run for it.");
    if (busy()) throw new Error(now.phase === "testing" ? "A test run is on its way." : "Forge is busy with the game right now.");
    now = { ...fresh(c), kind: "test" };
    (async () => {
        const b = await make(c);
        step("testing", "Playing it through without the game", { report: b.report });
        trial = spawn(process.execPath, [join(MOD, "lib", "testrun.mjs"), b.dir], { env: environment(b, b.dir), windowsHide: true, stdio: ["ignore", "pipe", "pipe"] });
        let rest = "", result, err = "";
        trial.stdout.on("data", d => { rest += d; const all = rest.split("\n"); rest = all.pop(); for (const l of all) try { const m = JSON.parse(l); if (m.progress) now.progress = m.progress; if (m.result) result = m.result; } catch { /* not for us */ } });
        trial.stderr.on("data", d => { err = (err + d).slice(-2000); });
        const code = await new Promise(r => trial.on("exit", r));
        trial = undefined;
        if (!result) throw new Error(now.phase === "testing" ? `The test run stopped${code ? ` (${code})` : ""}. ${err.trim().split("\n").at(-1) ?? ""}` : "The test run was stopped.");
        step("tested", result.ok ? "It holds together from start to end." : "Something does not work yet.", { result });
    })().catch(failed);
    return state();
}

// Of what earlier games left on this PC (traces, logs), only the newest few stay. The names begin with their time.
function tidy(dir, keep = 8) {
    try { for (const n of readdirSync(dir).filter(n => /^\d{8}/.test(n)).sort().slice(0, -keep)) rmSync(join(dir, n), { recursive: true, force: true }); } catch { /* nothing there yet, or something still open */ }
}

async function play(c, { guardian = "loaner", alone = 0 } = {}) {
    if (busy()) throw new Error("Forge is busy right now.");
    // The start goes through tools/ps4_setup/d1-full-game.ps1, which is the Windows one.
    if (process.platform !== "win32") throw new Error("Playing a creation in the game works on Windows only so far. Building and the test run work here.");
    if ((await alive()).length) throw new Error(SAY.alive);
    alone = versus(c) ? Number(alone) || 0 : 0;       // the side somebody walks the map as, or 0 for a match
    now = { ...fresh(c), kind: "play", alone };
    (async () => {
        const b = await make({ ...c, alone }), session = join(HOME, "sessions", new Date().toISOString().replace(/[-:]/g, "").slice(0, 15) + "-" + c.id);
        tidy(join(HOME, "sessions")); tidy(join(HOME, "runs"));
        mkdirSync(session, { recursive: true });
        step("checking", "Checking the game and the servers", { report: b.report, can: b.can });
        let own, note;
        if (b.kind === "match") own = storeCopy(session);
        else if (guardian === "mine") try { own = ownGuardian(session); } catch (e) { note = `Your own Guardian could not be copied (${e.message}) A loaner plays instead.`; }
        const env = environment(b, session);
        writeFileSync(join(session, "playtrace.txt"), "");       // the launcher wants every file it is told of to be there
        writeFileSync(join(session, "launch.env"), profile({ ...b, wipe: c.kind === "raid" && b.can.wipe }, session, own));
        const { args, warnings, emulator } = await preflight(b, session, env);
        if ((await alive()).length) throw new Error(SAY.alive);
        step("starting", "Starting the servers and the game", { session, note, warnings });
        const runs = join(HOME, "runs"), name = args[args.indexOf("-Name") + 1], of = () => existsSync(runs) ? readdirSync(runs).filter(n => n.endsWith(`-${name}`)) : [], before = new Set(of());
        mkdirSync(runs, { recursive: true });
        const log = openSync(join(session, "launcher.log"), "a");
        child = spawn(PWSH, args, { cwd: APP, env, windowsHide: true, stdio: ["ignore", log, log] });
        closeSync(log);
        const code = await new Promise((r, x) => { child.on("exit", r); child.on("error", x); });
        child = undefined;
        const run = of().find(n => !before.has(n));
        if (code || !run) throw new Error(`The game did not start. ${text(join(session, "launcher.log")).trim().split("\n").slice(-3).join(" ").slice(0, 400)}`);
        const mode = MODES[c.match?.mode];
        step("running", b.kind !== "match" ? "The game is starting. Press through the title screen; your creation begins by itself."
            : alone ? "The game is starting. Go to orbit and wait there: the map loads by itself." : `The game is starting. In orbit, open the Director, then Crucible, Private Match. Pick ${b.map} and ${mode.menu}, and start it.${b.sides.length ? ` ${b.sides.map(s => `${s.name} ${s.players === 1 ? "is one player and picks" : "picks"} ${s.lobby}.`).join(" ")}` : ""}`, { run: join(runs, run), match: b.kind === "match" });
        captions(session, b);
        if (alone && b.kind === "match") toMap(b, emulator, join(runs, run)).catch(e => { now.note = e.message; });
        await watch(session, join(runs, run), b);
    })().catch(failed);
    return state();
}

// Alone on a map: the project's own tool starts an activity from orbit (d1-winguest.py launch), once the game is there.
async function toMap(b, emulator, run) {
    const py = python(), log = join(dirname(emulator), "user", "log", "shad_log.txt"), seen = follow(log), at = () => { let last; for (const l of seen()) { const m = /Entering state '([^']+)'/.exec(l); if (m) last = m[1]; } return last; }, over = () => existsSync(join(run, "boot", "servers-stopped.txt"));
    if (!py) throw new Error(`Python 3 is needed to go to the map by itself. Go there by hand: Crucible, Private Match, ${b.map}.`);
    at();
    let state;
    for (let tries = 0; tries < 3; tries++) {
        while (state !== "setup:orbit") { if (over()) return; state = at() ?? state; if (state === "activity:in_world") return; await wait(1500); }
        now.message = "In orbit. The map loads in a moment; leave the Director closed.";
        await wait(5000);
        const r = await run_(py[0], [...py[1], join(APP, "tools", "ps4_setup", "d1-winguest.py"), "launch", "--activity-id", String(b.activity), "--confirm"], { cwd: APP, env: { ...process.env, D1_SHADPS4: dirname(emulator) } });
        if (r.code) throw new Error(`The map could not be started from orbit. ${(r.err || r.out).trim().split("\n").at(-1) ?? ""}`);
        for (const until = Date.now() + 240000; Date.now() < until; await wait(1500)) { if (over()) return; const s = at(); if (s) state = s; if (state === "activity:in_world") { now.message = `Walking ${b.map}. Look around as long as you like.`; return; } if (s === "setup:orbit") break; }
    }
    throw new Error("The map did not load.");
}

// Reads along until the servers have stopped.
async function watch(session, run, b) {
    const journal = follow(join(session, "journal.jsonl")), started = Date.now(), sides = b.sides?.length ? sideWords(session, b.sides) : () => {};
    let quiet;
    reader = () => { for (const l of journal()) try { hear(JSON.parse(l)); } catch { /* half a line */ } };
    for (;;) {
        reader();
        sides();
        if (existsSync(join(run, "boot", "servers-stopped.txt"))) break;
        const up = await alive().catch(() => RUNNING);
        quiet = up.length ? undefined : quiet ?? Date.now();
        if (quiet && Date.now() - quiet > 20000 && Date.now() - started > 60000) break;
        if (now.phase === "running" && !now.heard && Date.now() - started > 90000) { const e = join(run, "boot.err"); if (existsSync(e) && statSync(e).size) throw new Error(`The game did not start. ${text(e).trim().split("\n")[0].slice(0, 300)}`); }
        await wait(1000);
    }
    reader();
    reader = undefined;
    writeFileSync(join(session, "ended"), "");
    step("ended", now.complete ? "Complete." : "The game was closed.");
}
// In a match the servers do not say who is who, so Forge looks where the player of this PC comes in: the side that begins
// there is theirs, and its words come up once.
export function sideWords(session, sides) {
    const where = player(join(session, "playtrace.txt"));
    let told = false;
    return () => {
        const p = !told && where()?.position, s = p && sides.find(s => s.at.some(a => Math.hypot(a[0] - p[0], a[1] - p[1]) < 3 && Math.abs(a[2] - p[2]) < 4));
        if (!s) return;
        told = true;
        appendFileSync(join(session, "journal.jsonl"), JSON.stringify({ at: Date.now(), type: "big", text: s.name, note: s.words, seconds: 7 }) + "\n");
    };
}
function hear(e) {
    if (e.type === "where") { now.where = { position: e.position, yaw: e.yaw, at: e.at }; return; }
    now.heard = true;
    if (e.type === "step") { now.step = e.id; now.message = e.title; }
    if (e.type === "over") now.over = [...(now.over ?? []), e.id];
    if (e.type === "score") now.score = e;
    if (e.type === "complete") { now.complete = true; now.message = "Complete."; }
    now.events.push(e);
    if (now.events.length > 400) now.events.splice(0, 100);
}

// The lines of the story over the game (captions.ps1), in a window that takes no clicks.
function captions(session, b) {
    if (process.platform !== "win32") return;
    const p = spawn("powershell.exe", ["-NoProfile", "-ExecutionPolicy", "Bypass", "-STA", "-WindowStyle", "Hidden", "-File", join(MOD, "tools", "captions.ps1"), "-Session", session, "-Title", b.title.replace(/["\r\n]/g, " ")], { windowsHide: true, stdio: "ignore" });
    p.on("error", () => { now.note = "The captions over the game could not be shown. The lines are here instead."; });
}

function order(word) { if (now.session) appendFileSync(join(now.session, "control.txt"), word + "\n"); }
const api = {
    check: async c => ({ list: await trouble(c) }),
    test, play,
    skip() { if (now.phase !== "running") throw new Error("Nothing is being played."); order("skip"); return state(); },
    // The project's own way to end a session: the game first, then the servers, with everything saved.
    stop() {
        if (trial) { step("tested", "The test run was stopped."); trial.kill(); }
        else if (now.run && now.phase === "running") { mkdirSync(join(now.run, "boot"), { recursive: true }); writeFileSync(join(now.run, "boot", "stop"), ""); step("closing", "Closing the game and the servers"); }
        else if (!busy()) now = { phase: "idle" };
        return state();
    },
    state, where: () => { reader?.(); return now.where ?? {}; },
};
function state() { reader?.(); return now; }
