#!/usr/bin/env node
// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox without its page, with JSON for other tools. Offline, synthetic: not in-game.
//
//   sandbox-cli.mjs check --world W | --all [--json] [--no-wipe] [--jobs 2] [--out FILE]
//   sandbox-cli.mjs play --world W [--from N] [--limit SECONDS] [--json]
//   sandbox-cli.mjs back <activity-host.log> [--at SECONDS] [--run N] [--json]
//   sandbox-cli.mjs take --world W --draft NAME         a draft: a copy of the mission to change
//   sandbox-cli.mjs steps --draft NAME                  its steps and items, with their ids
//   sandbox-cli.mjs add --draft NAME --step s1 --place GROUP | --create OBJECT [--at INDEX]
//   sandbox-cli.mjs move --draft NAME --item i3 --step s2 [--at INDEX]
//   sandbox-cli.mjs remove --draft NAME --item i3
//   sandbox-cli.mjs undo --draft NAME
//   sandbox-cli.mjs diff --draft NAME [--out FILE]      the change as a patch against the world's scripts
//
// Common: --maps DIR (as for sandbox.mjs). D1_BUNDLES_DIR: your own content export; without it check reads only the
// script text, and names in a log stay row keys.

import { execFile } from "node:child_process";
import { existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath, pathToFileURL } from "node:url";
import { addItem, moveItemTo, removeItem } from "../sandbox/draft_ops.js";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { hung, parseLog, stateAt } from "../src/sandbox_back.mjs";
import { checkWorld, KINDS, NOT_CHECKED, scriptLines } from "../src/sandbox_check.mjs";
import { editDraft, outline, patch, undoDraft } from "../src/sandbox_edit.mjs";
import { listRows } from "../src/sandbox_client.mjs";
import { compile, declarable, declarations, draftDir, loadDraft, NAME, readWorld, saveDraft, takeApart } from "../src/sandbox_mission.mjs";
import { dataDir, headless, listWorlds, mapsDir, openWorld } from "./sandbox.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
export const SCRIPTS = resolve(HERE, "../../../ps4/scripts/56578");
export const CLI = fileURLToPath(import.meta.url);

export async function check({ world, maps = mapsDir(), wipe = true, scripts = join(SCRIPTS, world) }) {
  const { api } = await loadBullshcript();
  return checkWorld({ world, scripts, api, open: openWorld, maps, wipe });
}

// How many worlds at once: never none, which would check nothing.
export const jobsOf = (jobs) => Math.max(1, Math.trunc(jobs) || 2);

// Every world, each in a process of its own (a world's script options are read from the environment).
export async function checkAll({ maps = mapsDir(), wipe = true, jobs = 2, say = () => {} }) {
  const worlds = listWorlds(maps).map((w) => w.world);
  const results = new Array(worlds.length);
  let next = 0;
  const one = async () => {
    for (let i = next++; i < worlds.length; i = next++) {
      const args = [CLI, "check", "--world", worlds[i], "--maps", maps, "--json", ...(wipe ? [] : ["--no-wipe"])];
      results[i] = await new Promise((done) => execFile(process.execPath, args, { maxBuffer: 1 << 26, timeout: 10 * 60 * 1000 }, (error, out, err) => {
        try {
          done(JSON.parse(out));
        } catch {
          done({ world: worlds[i], problems: [], skipped: [], error: String(err || error?.message || "no answer").trim().split("\n").at(-1) });
        }
      }));
      say(`${i + 1}/${worlds.length} ${worlds[i]}`);
    }
  };
  await Promise.all(Array.from({ length: jobsOf(jobs) }, one));
  const counts = {};
  for (const p of results.flatMap((r) => r.problems)) {
    const id = `${p.kind} ${p.sure}${p.likely ? " (probably on purpose)" : ""}`;
    counts[id] = (counts[id] ?? 0) + 1;
  }
  return { worlds: results, counts, notChecked: NOT_CHECKED };
}

export async function back({ text, at, run, maps = mapsDir() }) {
  const runs = parseLog(text);
  const chosen = runs[run ?? runs.length - 1];
  if (!chosen) throw new Error(runs.length ? `the log has runs 0 to ${runs.length - 1}` : "no scripted mission in this log (D1_AH_SCRIPTS off?)");
  let rows = new Map();
  let lines;
  try {
    const client = await openWorld({ world: chosen.world, maps });
    rows = new Map([...client.rows].map(([key, r]) => [key, { name: r.name, at: client.place(key) }]));
    client.close();
    lines = scriptLines(join(SCRIPTS, chosen.world), chosen.world);
  } catch {
    // a world we have no scripts for: keys stay keys
  }
  const named = (key) => ({ key, ...(rows.get(key) ?? {}) });
  const events = chosen.events.map((e) => (e.key ? { ...e, ...named(e.key) } : e));
  const out = {
    runs: runs.map((r, i) => ({ run: i, activity: r.activity, world: r.world, seconds: r.seconds })),
    run: runs.indexOf(chosen), world: chosen.world, seconds: chosen.seconds, events,
    hung: hung(chosen, lines),
  };
  if (at !== undefined) out.state = stateAt({ ...chosen, events }, at);
  return out;
}

const option = (argv, name) => {
  const i = argv.indexOf(name);
  return i < 0 ? undefined : argv[i + 1];
};

// 0: nothing to look at. 1: problems listed. 2: a world, or every world, was not checked. "Probably on purpose" does
// not count.
export const exitCode = (worlds) => (worlds.length === 0 || worlds.some((w) => w.error) ? 2 : worlds.some((w) => w.problems.some((p) => !p.likely)) ? 1 : 0);

const EDITS = ["take", "steps", "add", "move", "remove", "undo", "diff"];

// A name the phase's script declares, or a row of the world the phase may use.
async function known(info, phase, name, type, maps) {
  const own = info.phases.find((p) => p.phase === phase);
  if (own?.file && declarations(own.file.text).get(name) === type) return true;
  const client = await openWorld({ world: info.world, maps });
  const phases = info.phases.map((p) => p.phase);
  const found = listRows(client.session).some((r) => {
    const say = r.kind === type ? declarable(r, phases) : {};
    return say.name === name && [null, phase].includes(say.phase);
  });
  client.close();
  return found;
}

async function draftCommand(command, argv, maps) {
  const data = dataDir();
  const name = option(argv, "--draft");
  if (!NAME.test(name ?? "")) throw new Error(`${command} wants --draft NAME (2 to 32 of a-z, 0-9 and -)`);
  const dirOf = (world) => join(SCRIPTS, String(world).replace(/\W/g, ""));
  const at = option(argv, "--at") === undefined ? undefined : Number(option(argv, "--at"));
  const item = option(argv, "--item");
  const step = option(argv, "--step");
  let draft;
  if (command === "take") {
    const world = option(argv, "--world");
    if (!world) throw new Error("take wants --world");
    if (existsSync(join(draftDir(data, name), "draft.json"))) throw new Error(`there is already a draft named ${name}`);
    draft = takeApart(readWorld(dirOf(world), world), name);
    saveDraft(data, draft);
  } else if (command === "steps") draft = loadDraft(data, name);
  else if (command === "diff") {
    draft = loadDraft(data, name);
    const text = patch(draft, dirOf(draft.world));
    const out = option(argv, "--out");
    if (out) writeFileSync(out, text);
    else process.stdout.write(text);
    if (!text) console.error("no difference from the world's own scripts");
    return;
  } else if (command === "undo") draft = undoDraft(data, name);
  else if (command === "remove") draft = editDraft(data, name, (d) => removeItem(d, item));
  else if (command === "move") draft = editDraft(data, name, (d) => moveItemTo(d, item, step, at));
  else {
    const [verb, row, type] = option(argv, "--place") ? ["place", option(argv, "--place"), "squad"] : ["create", option(argv, "--create"), "object"];
    if (!row || !step) throw new Error("add wants --step and --place GROUP or --create OBJECT");
    const before = loadDraft(data, name);
    const phase = before.phases.find((p) => p.steps.some((s) => s.id === step))?.phase;
    if (!phase) throw new Error(`no step ${step}`);
    if (!(await known(readWorld(dirOf(before.world), before.world), phase, row, type, maps))) throw new Error(`${phase} has no ${type} named ${row}`);
    draft = editDraft(data, name, (d) => addItem(d, step, { do: { verb, row } }, at));
  }
  // what the page plays
  if (command !== "steps") compile(draft, dirOf(draft.world), join(draftDir(data, name), "build"));
  console.log(argv.includes("--json") ? JSON.stringify(draft) : outline(draft).join("\n"));
}

const where = (p) => (p.file ? `${p.file}:${p.line}` : "(no line)");

async function main([command, ...argv]) {
  const json = argv.includes("--json");
  const world = option(argv, "--world");
  const maps = mapsDir(option(argv, "--maps"));
  const print = (value) => console.log(JSON.stringify(value));
  if (EDITS.includes(command)) return draftCommand(command, argv, maps);
  if (command === "check") {
    const wipe = !argv.includes("--no-wipe");
    if (!world && !argv.includes("--all")) throw new Error("check wants --world W or --all");
    const result = world ? await check({ world, maps, wipe, scripts: option(argv, "--scripts") })
      : await checkAll({ maps, wipe, jobs: Number(option(argv, "--jobs") ?? 2), say: (l) => console.error(l) });
    if (!world) {
      // The page's list over all missions reads this file.
      const out = resolve(option(argv, "--out") ?? join(dataDir(), "problems.json"));
      mkdirSync(dirname(out), { recursive: true });
      writeFileSync(out, JSON.stringify(result));
    }
    const list = result.worlds ?? [result];
    process.exitCode = exitCode(list);
    if (json) return print(result);
    const line = (r, p) => console.log(`${r.world}  ${p.sure}  ${p.kind}  ${where(p)}  ${p.text}`);
    for (const r of list) {
      if (r.error) console.log(`${r.world}: not checked: ${r.error}`);
      for (const p of r.problems) if (!p.likely) line(r, p);
      for (const s of r.skipped) console.log(`${r.world}: ${s}`);
    }
    const onPurpose = list.flatMap((r) => r.problems.filter((p) => p.likely).map((p) => [r, p]));
    if (onPurpose.length > 0) console.log(`# probably on purpose (${onPurpose.length}):`);
    for (const [r, p] of onPurpose) line(r, p);
    for (const [kind, n] of Object.entries(result.counts ?? {}).sort()) console.log(`${n}\t${kind}`);
    for (const [kind, what] of world ? [] : Object.entries(KINDS)) console.log(`# ${kind}: ${what}`);
    for (const n of NOT_CHECKED) console.log(`# not checked: ${n}`);
    return undefined;
  }
  if (command === "play") {
    if (!world) throw new Error("play wants --world");
    const from = option(argv, "--from") === undefined ? undefined : Number(option(argv, "--from"));
    const result = await headless({ world, maps, from, limit: Number(option(argv, "--limit") ?? 1800) });
    if (json) return print(result);
    console.log(`${world}: ${result.summary.outcome} after ${result.summary.seconds} s of simulation, step ${result.summary.step}`);
    for (const f of result.findings) console.log(`  [${f.t} s] ${f.finding}: ${f.text}`);
    return undefined;
  }
  if (command === "back") {
    const file = argv.find((a, i) => !a.startsWith("--") && !argv[i - 1]?.startsWith("--at") && !["--run", "--maps"].includes(argv[i - 1]));
    if (!file) throw new Error("back wants an activity-host.log");
    const at = option(argv, "--at") === undefined ? undefined : Number(option(argv, "--at"));
    const run = option(argv, "--run") === undefined ? undefined : Number(option(argv, "--run"));
    const result = await back({ text: readFileSync(file, "utf8"), at, run, maps });
    if (json) return print(result);
    console.log(`${result.world}: run ${result.run} of ${result.runs.length}, ${result.seconds} s`);
    if (result.state) console.log(JSON.stringify(result.state, null, 1));
    else for (const e of result.events) console.log(`  [${e.t} s] ${e.kind} ${e.name ?? e.key ?? e.text ?? ""}${e.count === undefined ? "" : ` ${e.count}`}`);
    const h = result.hung;
    if (h) {
      console.log(`longest quiet: ${h.seconds} s from ${h.from} s in ${h.step}; enemies alive: ${h.alive.join(", ") || "none"}`);
      for (const w of h.waits) console.log(`  the step's script waits at ${where(w)}: ${w.code}`);
    }
    return undefined;
  }
  throw new Error(`want check, play, back, ${EDITS.join(", ")}`);
}

if (process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href) {
  await main(process.argv.slice(2)).catch((error) => {
    console.error(`sandbox: ${error.message}`);
    process.exitCode = 2;
  });
}
