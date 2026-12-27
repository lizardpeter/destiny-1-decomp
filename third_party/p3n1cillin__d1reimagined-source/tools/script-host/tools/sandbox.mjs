#!/usr/bin/env node
// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox (README.md, "Mission sandbox"): a world's mission scripts against a simulated client, on a
// page served to this computer only, or headless. Offline, synthetic: not in-game.
//
//   node tools/script-host/tools/sandbox.mjs [--world W] [--port N] [--maps DIR] [--state DIR [--control FILE]]
//   node tools/script-host/tools/sandbox.mjs --world W --auto --json [--from N] [--limit SECONDS]
//
// D1_BUNDLES_DIR: the private content export (without it, stand-in rows). The data folder is
// <user data>/ProjectTiger/sandbox (D1_SANDBOX_DATA): maps/ (or D1_SANDBOX_MAPS, --maps: <world>.map.json and
// <world>.glb) and drafts/. Exported mods go to <user data>/ProjectTiger/mods (D1_USER_MODS_DIR).

import { createReadStream, existsSync, readdirSync, readFileSync, statSync } from "node:fs";
import { execFile } from "node:child_process";
import { createServer } from "node:http";
import { homedir } from "node:os";
import { dirname, join, relative, resolve } from "node:path";
import { createHash, randomBytes } from "node:crypto";
import { fileURLToPath, pathToFileURL } from "node:url";
import { findBullshcript } from "../src/bullshcript.mjs";
import { bossTest } from "./strike-gen/carry.mjs";
import { listRows, SimClient, walkMap } from "../src/sandbox_client.mjs";
import {
  checkShape, compile, declarable, draftDir, encounterLines, exportMod, listDrafts, loadDraft, placeable, placements, readWorld, saveDraft, takeApart, threadsOf, usesOf, warnings,
} from "../src/sandbox_mission.mjs";
import { NOT_CHECKED } from "../src/sandbox_check.mjs";
import { newProblems, patch } from "../src/sandbox_edit.mjs";
import { controlLine, readLive, STALE, writeControl } from "../src/sandbox_live.mjs";
import { Sidecar } from "../src/sidecar.mjs";
import { bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const REPO = resolve(HERE, "../../..");
const SCRIPTS = join(REPO, "ps4/scripts/56578");
const CLI = join(HERE, "sandbox-cli.mjs");
const FIXTURES = join(REPO, "ps4/fixtures/56578");
const SITE = join(HERE, "../sandbox");
const MAP_TOOL = join(REPO, "tools/ps4_setup/d1-sandbox-map.py");
const GEO_TOOL = join(REPO, "tools/ps4_setup/d1-sandbox-geometry.py");
const TYPES = { ".html": "text/html", ".js": "text/javascript", ".css": "text/css" };
const MAX_BODY = 4096;
const MAX_DRAFT = 1 << 20;
const MAX_ADVANCE = 600;
// The host empties these outside D1_AH_SCRIPTS_ROWS_ACTIVITIES (full-game.env says so).
const ROWS_ONLY = ["SQUAD_GENERATION", "HOP_ONS", "OBJECT_STATES", "ABILITIES", "CARRIERS"].map((k) => `D1_AH_SCRIPTS_${k}`);

const table = (path) => (existsSync(path) ? readFileSync(path, "utf8") : "").split(/\r?\n/).filter((l) => l && !l.startsWith("#"));

// The script options our servers give the sidecar: full-game.env's [sidecar] and the D1_AH_SCRIPTS_* of [server].
export function serverOptions(text = readFileSync(join(REPO, "ps4/profiles/full-game.env"), "utf8")) {
  const out = {};
  let section = "";
  for (const line of text.split(/\r?\n/)) {
    if (line.startsWith("[")) section = line.trim();
    const at = /^(D1_(?:AH_)?SCRIPTS_[A-Z0-9_]+)=(.*)$/.exec(line);
    if (!at || (section !== "[server]" && section !== "[sidecar]")) continue;
    if (at[2].includes("${") || /_DIR(_FOR)?$/.test(at[1])) continue;
    out[at[1]] = at[2];
  }
  return out;
}

// The one plain line of a failed tool: its "Error:" line, or the last one it wrote.
const reason = (text) => {
  const lines = String(text).split("\n").map((l) => l.trim()).filter(Boolean);
  return (lines.find((l) => l.startsWith("Error:")) ?? lines.at(-1) ?? "").slice(0, 300);
};

// The world's map, then its level geometry, from the user's own game data. `run(tool)` runs one of them. A world
// without geometry still works: the returned note says in one line why there is none.
export async function makeWorld(name, maps, run) {
  if (!existsSync(join(maps, `${name}.map.json`))) {
    await run(MAP_TOOL).catch((error) => {
      throw new Error(`the map could not be made: ${String(error.message).trim().slice(-400)}`);
    });
  }
  try {
    await run(GEO_TOOL);
    return "";
  } catch (error) {
    return `No level geometry, walk map only: ${reason(error.message)}`;
  }
}

// [{ index, world, name, activity, map }] of the worlds that have scripts.
export function listWorlds(maps) {
  const names = new Map();
  for (const line of table(join(FIXTURES, "worlds/activities.tsv"))) {
    const [index, , name, , world] = line.split("\t");
    if (!names.has(index)) names.set(index, name);
    if (!names.has(`w ${world}`)) names.set(`w ${world}`, { index: Number(index), name });
  }
  const bound = table(join(FIXTURES, "scripts/activities.txt")).map((line) => {
    const [index, activity, ...rest] = line.split(/\s+/);
    return { index: Number(index), activity, world: rest.find((c) => c.startsWith("world="))?.slice(6) ?? activity };
  });
  return readdirSync(SCRIPTS, { withFileTypes: true })
    .filter((e) => e.isDirectory() && existsSync(join(SCRIPTS, e.name, "es")))
    .map((e) => e.name)
    .sort()
    .map((world) => {
      const first = bound.find((b) => b.world === world);
      const named = names.get(`w ${world}`);
      const index = first?.index ?? named?.index ?? null;
      return {
        index,
        world,
        name: names.get(String(index)) ?? named?.name ?? world,
        activity: first?.activity ?? world,
        map: existsSync(join(maps, `${world}.map.json`)),
      };
    });
}

export function dataDir(env = process.env, platform = process.platform) {
  if (env.D1_SANDBOX_DATA) return resolve(env.D1_SANDBOX_DATA);
  const user = platform === "win32" ? (env.LOCALAPPDATA ?? join(homedir(), "AppData/Local"))
    : platform === "darwin" ? join(homedir(), "Library/Application Support")
      : (env.XDG_DATA_HOME || join(homedir(), ".local/share"));
  return join(user, "ProjectTiger/sandbox");
}

export const mapsDir = (flag, env = process.env) => resolve(flag || env.D1_SANDBOX_MAPS || join(dataDir(env), "maps"));
export const modsDir = (data, env = process.env) => resolve(env.D1_USER_MODS_DIR || join(data, "../mods"));

// The page's own files, by the path they are asked for.
export function siteFiles() {
  const out = new Map();
  for (const e of readdirSync(SITE, { recursive: true, withFileTypes: true })) {
    const type = TYPES[e.name.slice(e.name.lastIndexOf("."))];
    if (!e.isFile() || !type) continue;
    const full = join(e.parentPath, e.name);
    out.set(`/${relative(SITE, full).replaceAll("\\", "/")}`, { full, type });
  }
  out.set("/", out.get("/index.html"));
  return out;
}

// A started SimClient of one world, set up as the sidecar sets up a live one.
export async function openWorld({ world, index, phase, maps = mapsDir(), scripts, seed = 1, ...options }) {
  const entry = listWorlds(maps).find((w) => w.world === world);
  if (!entry) throw new Error(`no scripts for world ${world}`);
  const activityIndex = index ?? entry.index;
  const line = table(join(FIXTURES, "scripts/activities.txt")).map((l) => l.split(/\s+/)).find((l) => Number(l[0]) === activityIndex);
  const activity = line && (line.find((c) => c.startsWith("world="))?.slice(6) ?? line[1]) === world ? line[1] : entry.activity;

  const knobs = serverOptions();
  const rows = (knobs.D1_AH_SCRIPTS_ROWS_ACTIVITIES ?? "").split(",");
  if (knobs.D1_AH_SCRIPTS_ROWS_ACTIVITIES && !rows.includes(String(activityIndex))) for (const k of ROWS_ONLY) knobs[k] = "";
  // The session's modules read these from the environment itself.
  Object.assign(process.env, knobs);

  const out = [];
  const env = { ...process.env, D1_SCRIPTS_DIR: scripts ?? join(SCRIPTS, world), D1_SCRIPTS_DIR_FOR: "" };
  const sidecar = new Sidecar({ write: (m) => out.push(m), env, logLua: false });
  await sidecar.line(JSON.stringify({ type: "hello", activity, seed }));
  const session = sidecar.session;
  if (!session) throw new Error(out.find((m) => m.type === "error")?.text ?? "the session did not start");

  const mapPath = join(maps, `${world}.map.json`);
  const map = existsSync(mapPath) ? JSON.parse(readFileSync(mapPath, "utf8")) : undefined;
  const bundlesPath = bundlesPathFor(activity, env);
  const slices = bundlesPath ? readBundlesFile(bundlesPath).slices : undefined;
  const client = new SimClient(session, { ...options, map, slices });
  client.world = world;
  client.standIn = session.standIn;
  client.compileErrors = session.loaded().compile_errors;
  client.start(phase);
  // A raid is a fireteam of six: they hold several places and clear them as fast.
  if (world.includes("raid")) client.act({ do: "party", count: 6 });
  return client;
}

// ---- The page -------------------------------------------------------------------------------------------------

// `state`: the folder the sidecar writes a running mission to (D1_SCRIPTS_STATE); `control`: that run's control file.
export function createSandboxServer({ maps = mapsDir(), data = dataDir(), open = openWorld, world, setup, state: stateDir, control } = {}) {
  // Writing to a running game wants the token only this server's own page can read.
  const token = randomBytes(16).toString("hex");
  let client;
  let opening = Promise.resolve();
  let playing = false;
  let speed = 1;
  let opened;
  const streams = new Set();
  const send = (event) => {
    const line = `data: ${JSON.stringify(event)}\n\n`;
    for (const res of streams) res.write(line);
  };
  let runs = 0;
  const state = () => ({
    type: "state", world: client?.world ?? null, draft: opened?.draft ?? null, run: runs,
    standIn: client?.standIn ?? false, playing, speed, ...(client ? client.snapshot() : { t: 0 }),
  });
  const fail = (error) => {
    playing = false;
    send({ type: "log", t: client?.t ?? 0, text: `the simulation stopped: ${error.message}` });
  };
  // `until`: play with the auto player up to this step, so that what came before it has really happened.
  const openNow = ({ until, ...request }) => {
    opening = opening.catch(() => {}).then(async () => {
      playing = false;
      client?.close();
      client = undefined;
      const scripts = request.draft ? join(draftDir(data, request.draft), "build") : undefined;
      let quiet = Boolean(until);
      client = await open({ ...request, maps, scripts, onEvent: (e) => quiet || send(e) });
      runs++;
      opened = request;
      if (until) {
        const { auto } = client;
        client.auto = true;
        while (!client.outcome && client.phase < until && client.t < 1800) client.tick();
        if (client.phase < until) {
          client.note(`the auto player did not get there: jumped to step ${until}`);
          client.act({ do: "phase", index: until });
        }
        client.auto = auto;
        quiet = false;
      }
      send(state());
    });
    return opening;
  };
  let beat = 0;
  const timer = setInterval(() => {
    if (!playing || !client) return;
    try {
      for (let i = 0; i < speed && !client.outcome; i++) client.tick();
      if (client.outcome) playing = false;
      if (++beat % 3 === 0 || !playing) send(state());
    } catch (error) {
      fail(error);
    }
  }, 100);
  timer.unref();

  async function act(command) {
    if (command.do === "restart" || command.do === "goto") {
      if (!opened) throw new Error("nothing is open");
      const { auto, fight, party } = client ?? {};
      const until = command.do === "goto" && Number.isInteger(command.phase) && command.phase > 0 ? command.phase : undefined;
      await openNow({ ...opened, auto, fight, party, until });
      return;
    }
    if (command.do === "play" || command.do === "pause") playing = command.do === "play";
    else if (command.do === "speed") {
      if (![1, 4, 16].includes(command.x)) throw new Error("speed wants 1, 4 or 16");
      speed = command.x;
    } else {
      if (!client) throw new Error("nothing is open");
      if (command.do === "advance") {
        const seconds = Math.min(MAX_ADVANCE, Number(command.seconds));
        if (!(seconds > 0)) throw new Error("advance wants seconds");
        for (let i = 0; i < seconds * client.hz; i++) client.tick();
      } else client.act(command);
    }
    send(state());
  }

  // One world's problem list, from the command line tool in a process of its own: the page keeps answering.
  const checking = new Map();
  function problemsOf(name) {
    worldDir(name);
    if (!checking.has(name)) {
      const args = [join(HERE, "sandbox-cli.mjs"), "check", "--world", name, "--maps", maps, "--json"];
      checking.set(name, new Promise((done, failed) => execFile(process.execPath, args, { maxBuffer: 1 << 26, timeout: 10 * 60 * 1000 }, (error, out) => {
        try {
          done({ ...JSON.parse(out), notChecked: NOT_CHECKED });
        } catch {
          failed(new Error(`the check did not finish${error ? `: ${reason(error.message)}` : ""}`));
        }
      })).finally(() => checking.delete(name)));
    }
    return checking.get(name);
  }

  // The world's map and level, made from the user's own game data by the two tools in tools/ps4_setup.
  const making = new Map(); // by world: a second open while it is being made waits for the first
  function makeMap(name) {
    if (!making.has(name)) making.set(name, makeNow(name).finally(() => making.delete(name)));
    return making.get(name);
  }
  async function makeNow(name) {
    worldDir(name);
    if (!process.env.D1_BUNDLES_DIR) throw new Error("making a map needs your own game data: set D1_BUNDLES_DIR and start the sandbox again");
    const python = process.env.D1_PYTHON || (process.platform === "win32" ? "python" : "python3");
    return makeWorld(name, maps, (tool) => new Promise((done, failed) => execFile(python, ["-B", tool, name, "--out", maps], { env: { ...process.env, D1_NODE: process.env.D1_NODE || process.execPath }, timeout: 15 * 60 * 1000, maxBuffer: 1 << 24 }, (error, _out, err) => {
      if (error) failed(new Error(String(err || error.message)));
      else done();
    })));
  }

  // ---- Drafts ----

  const worldDir = (name) => {
    if (!listWorlds(maps).some((w) => w.world === name)) throw new Error(`no scripts for world ${name}`);
    return join(SCRIPTS, name);
  };

  // The mission as steps: the saved draft of that name, or the world's own taken apart; with what each item touches
  // and what is odd about it.
  function mission(draft, info) {
    const uses = {};
    const calls = {}; // item -> the encounter blocks it runs that place something
    const encounters = {};
    for (const p of draft.phases) {
      for (const step of p.steps) {
        for (const item of step.items) {
          if (item.code === undefined) continue;
          uses[item.id] = usesOf(info, p.phase, item.code);
          calls[item.id] = threadsOf(info, p.phase, item.code);
          for (const key of calls[item.id]) {
            const [unit, block] = key.split("/");
            if (encounters[key]) encounters[key].shared++;
            else {
              const lines = encounterLines(info, draft, unit, block);
              encounters[key] = { unit, block, lines, places: placements(info.units.get(unit), lines), known: Object.fromEntries(placeable(info.units.get(unit))), shared: 1 };
            }
          }
        }
      }
    }
    const live = client?.world === draft.world ? client : undefined;
    const rows = live ? listRows(live.session) : [];
    const walk = live?.map?.mesh?.length ? walkMap(live.map.mesh) : undefined;
    const notes = warnings(draft, info, {
      rows, walk, place: (key) => live?.place(key), isBoss: bossTest(),
      rowReports: Boolean(live?.session.rowReports),
    });
    return {
      draft, uses, calls, encounters, warnings: notes,
      phases: info.phases.map((p) => ({ phase: p.phase, region: p.region, editable: Boolean(p.main) })),
    };
  }

  // Saves, compiles and tries the draft once: the compiler's and the binder's complaints go with the warnings.
  async function saveAndCheck(draft) {
    const dir = worldDir(String(draft?.world));
    checkShape(draft, readWorld(dir, draft.world));
    saveDraft(data, draft);
    const build = join(draftDir(data, draft.name), "build");
    const { info, changed, reordered } = compile(draft, dir, build);
    const trial = await open({ world: draft.world, maps, scripts: build });
    const errors = trial.compileErrors.map(String);
    const unbound = trial.unresolved ?? [];
    trial.close();
    const answer = mission(draft, info);
    for (const text of errors) answer.warnings.push({ text: `the scripts do not compile: ${text}` });
    for (const name of unbound) answer.warnings.push({ text: `${name} binds to no row of this world` });
    return { ...answer, changed, reordered };
  }

  // The command line's check, in processes of their own so the page stays answering: only what the draft brought.
  async function checkDraft(name) {
    const draft = loadDraft(data, name);
    // its own folder: "build" is what the page is playing
    const build = join(draftDir(data, draft.name), "check");
    compile(draft, worldDir(draft.world), build);
    const run = (more) => new Promise((done, fail) => {
      execFile(process.execPath, [CLI, "check", "--world", draft.world, "--maps", maps, "--json", ...more], { maxBuffer: 1 << 26, timeout: 10 * 60 * 1000 }, (error, out, err) => {
        try {
          done(JSON.parse(out));
        } catch {
          fail(new Error(`the check did not finish: ${String(err || error?.message).trim().split("\n").at(-1)}`));
        }
      });
    });
    const [before, after] = [await run([]), await run(["--scripts", build])];
    return { problems: newProblems(before.problems, after.problems), skipped: after.skipped };
  }

  const site = siteFiles();
  // The page's one inline script is its import map.
  const inline = /<script type="importmap">([\s\S]*?)<\/script>/.exec(readFileSync(site.get("/").full, "utf8"))?.[1];
  const scriptSrc = inline ? ` 'sha256-${createHash("sha256").update(inline.replaceAll("\r\n", "\n")).digest("base64")}'` : "";
  const policy = `default-src 'self'; script-src 'self'${scriptSrc}; img-src 'self' blob: data:; connect-src 'self' blob:; frame-ancestors 'none'`;

  const server = createServer(async (req, res) => {
    const reply = (status, body, type = "application/json") => {
      res.writeHead(status, {
        "Cache-Control": "no-store", "Content-Security-Policy": policy,
        "Content-Type": `${type}; charset=utf-8`, "X-Content-Type-Options": "nosniff",
      });
      res.end(body);
    };
    const json = (status, value) => reply(status, JSON.stringify(value));
    // Only this computer's own page: a foreign Host is DNS rebinding, a foreign Origin another site's script.
    const port = server.address().port;
    const hosts = [`127.0.0.1:${port}`, `localhost:${port}`];
    if (!hosts.includes(req.headers.host) || (req.headers.origin !== undefined && !hosts.some((h) => req.headers.origin === `http://${h}`))) {
      return json(403, { error: "refused" });
    }
    try {
      const { pathname, searchParams } = new URL(req.url, "http://127.0.0.1");
      if (req.method === "GET") {
        const file = site.get(pathname);
        // Line ends as the hash above has them, however the files were checked out.
        if (file) return reply(200, pathname === "/" ? readFileSync(file.full, "utf8").replaceAll("\r\n", "\n") : readFileSync(file.full), file.type);
        if (pathname === "/favicon.ico") return reply(204, "");
        if (pathname === "/api/worlds") return json(200, listWorlds(maps).map(({ index, world: w, name, map }) => ({ index, world: w, name, map })));
        if (pathname === "/api/map") {
          const path = client && join(maps, `${client.world}.map.json`);
          return path && existsSync(path) ? reply(200, readFileSync(path)) : reply(204, "");
        }
        if (pathname === "/api/geo") {
          const path = client && join(maps, `${client.world}.glb`);
          if (!path || !existsSync(path)) return reply(204, "");
          res.writeHead(200, { "Cache-Control": "no-store", "Content-Type": "model/gltf-binary", "Content-Length": statSync(path).size });
          createReadStream(path).pipe(res);
          return undefined;
        }
        if (pathname === "/api/rows") {
          if (!client) return json(200, []);
          const phases = client.session.activity.phases.map((p) => p.name);
          return json(200, listRows(client.session).map(({ row, bundle, memberItems, ...entry }) => ({ ...entry, declare: declarable(entry, phases) })));
        }
        if (pathname === "/api/setup") {
          return json(200, { runtime: Boolean(findBullshcript()), bundles: Boolean(process.env.D1_BUNDLES_DIR), geometry: existsSync(GEO_TOOL) ? `python ${relative(REPO, GEO_TOOL).replaceAll("\\", "/")} WORLD` : null, launcher: setup?.status() });
        }
        if (pathname === "/api/drafts") return json(200, listDrafts(data));
        if (pathname === "/api/live") {
          if (!stateDir) return reply(204, "");
          return json(200, { ...readLive(stateDir, searchParams.get("id")), stale: STALE, control: Boolean(control), token });
        }
        if (pathname === "/api/problems") {
          const name = searchParams.get("world");
          if (name) return json(200, await problemsOf(name));
          // The list over all missions is made by `sandbox-cli.mjs check --all`.
          const path = join(data, "problems.json");
          return existsSync(path) ? reply(200, readFileSync(path)) : reply(204, "");
        }
        if (pathname === "/api/patch") {
          const draft = loadDraft(data, String(searchParams.get("draft")));
          const text = patch(draft, worldDir(draft.world));
          if (!text) return json(409, { error: "the draft does not differ from the world's own mission" });
          res.setHeader("Content-Disposition", `attachment; filename="${draft.world}-${draft.name}.patch"`);
          return reply(200, text, "text/plain; charset=utf-8");
        }
        if (pathname === "/api/mission") {
          const name = searchParams.get("draft");
          const draft = name ? loadDraft(data, name) : undefined;
          const w = draft?.world ?? searchParams.get("world");
          const info = readWorld(worldDir(w), w);
          return json(200, mission(draft ?? takeApart(info), info));
        }
        if (pathname === "/api/events") {
          res.writeHead(200, { "Cache-Control": "no-store", "Content-Type": "text/event-stream" });
          streams.add(res);
          req.on("close", () => streams.delete(res));
          res.write(`data: ${JSON.stringify(state())}\n\n`);
          return undefined;
        }
      } else if (req.method === "POST" && ["/api/open", "/api/do", "/api/draft", "/api/export", "/api/check", "/api/make", "/api/live/do"].includes(pathname)) {
        if (!/^application\/json\b/.test(req.headers["content-type"] ?? "")) return json(415, { error: "want application/json" });
        const limit = pathname === "/api/draft" ? MAX_DRAFT : MAX_BODY;
        const chunks = [];
        let size = 0;
        for await (const chunk of req) {
          size += chunk.length;
          if (size > limit) {
            res.setHeader("Connection", "close");
            return json(413, { error: "too large" });
          }
          chunks.push(chunk);
        }
        const body = JSON.parse(Buffer.concat(chunks).toString("utf8"));
        if (pathname === "/api/live/do") {
          if (req.headers["x-d1-token"] !== token) return json(403, { error: "refused" });
          if (!control) return json(409, { error: "start the sandbox with --control FILE to act in the game" });
          // the mission the page shows
          const live = readLive(stateDir, typeof body.instance === "string" ? body.instance : undefined);
          if (!live || live.age > STALE) return json(409, { error: "no running mission is being read" });
          const rows = client?.world === live.state.world ? listRows(client.session) : [];
          const said = [...live.state.squads ?? [], ...live.state.triggers ?? []];
          const line = controlLine(body, (key) => (rows.find((r) => r.key === key) ?? said.find((r) => r.key === key))?.name);
          writeControl(control, line);
          return json(200, { ok: true, line });
        }
        if (pathname === "/api/retry") setup?.retry();
        else if (pathname === "/api/make") {
          try {
            const note = await makeMap(String(body.world));
            if (note) setup?.log(`${String(body.world)}: ${note}`);
            return json(200, { ok: true, note });
          } catch (error) {
            if (!setup) throw error;
            setup.log(`${String(body.world)}: ${error.message}`);
            throw new Error("The map could not be made. The details are in sandbox.log in the Project Tiger data folder.");
          }
        } else if (pathname === "/api/open") {
          const integer = (v) => (Number.isInteger(v) && v >= 0 ? v : undefined);
          if (body.draft) {
            const draft = loadDraft(data, String(body.draft));
            await saveAndCheck(draft);
            await openNow({ world: draft.world, draft: draft.name });
          } else await openNow({ world: String(body.world), index: integer(body.index), phase: integer(body.phase) });
        } else if (pathname === "/api/draft") return json(200, await saveAndCheck(body.draft));
        else if (pathname === "/api/check") return json(200, await checkDraft(String(body.draft)));
        else if (pathname === "/api/export") {
          const draft = loadDraft(data, String(body.draft));
          const dir = exportMod(draft, worldDir(draft.world), modsDir(data));
          return json(200, { ok: true, mod: draft.name, folder: dir });
        } else await act(body);
        return json(200, { ok: true });
      }
      return json(404, { error: "not found" });
    } catch (error) {
      return json(400, { error: error.message });
    }
  });
  server.on("close", () => {
    clearInterval(timer);
    client?.close();
    for (const res of streams) res.end();
  });
  server.ready = world ? openNow({ world }) : Promise.resolve();
  return server;
}

// ---- Command line ---------------------------------------------------------------------------------------------

export async function headless({ world, maps, scripts, from, limit = 1800 }) {
  const client = await openWorld({ world, scripts, maps, phase: from, auto: true });
  try {
    const outcome = client.run(limit);
    const counts = {};
    for (const f of client.findings) counts[f.finding] = (counts[f.finding] ?? 0) + 1;
    return {
      findings: client.findings,
      summary: {
        summary: world, outcome, seconds: Math.round(client.t), step: `${client.phase + 1}/${client.session.activity.phases.length}`,
        findings: counts, map: Boolean(client.map), metres: Math.round(client.walked), teleports: client.teleports ?? 0,
        steps_walked: [...client.steps.values()].map((x) => ({ step: x.step, name: x.name, seconds: Math.round(x.to - x.from), metres: Math.round(x.metres) })), ...(client.standIn ? { content: "stand-in rows" } : {}),
        ...(client.compileErrors.length ? { compileErrors: client.compileErrors.length } : {}),
      },
    };
  } finally {
    client.close();
  }
}

async function main(argv) {
  const opt = (name) => {
    const at = argv.indexOf(name);
    return at < 0 ? undefined : argv[at + 1];
  };
  const world = opt("--world");
  const maps = mapsDir(opt("--maps"));
  if (argv.includes("--auto")) {
    if (!world) throw new Error("--auto wants --world");
    const from = opt("--from") === undefined ? undefined : Number(opt("--from"));
    const { findings, summary } = await headless({ world, maps, from, limit: Number(opt("--limit") ?? 1800) });
    if (argv.includes("--json")) {
      for (const line of [...findings, summary]) console.log(JSON.stringify(line));
    } else {
      console.log(`${world}: ${summary.outcome} after ${summary.seconds} s of simulation, step ${summary.step}`);
      for (const f of findings) console.log(`  [${f.t} s] ${f.finding}: ${f.text}`);
    }
    return;
  }
  const server = createSandboxServer({ maps, world, state: opt("--state"), control: opt("--control") });
  server.listen(Number(opt("--port") ?? 8791), "127.0.0.1", () => console.log(`mission sandbox: http://127.0.0.1:${server.address().port}/`));
  await server.ready;
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  await main(process.argv.slice(2)).catch((error) => {
    console.error(`mission sandbox: ${error.message}`);
    process.exitCode = 1;
  });
}
