// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox's problem list (tools/sandbox-cli.mjs check, and the page). Each entry says how sure it is:
//   certain  read straight from the script text
//   seen     happened in the simulated run, under our servers' script options
//   maybe    happened in the simulation, but a limit of the simulation can cause it too
// None of them is proof of anything in game.

import { join } from "node:path";
import { lintWorld } from "../tools/timer-lint.mjs";
import { readWorld } from "./sandbox_mission.mjs";

export const SURE = Object.freeze(["certain", "seen", "maybe"]);
export const KINDS = Object.freeze({
  timer: "a step that ends only by a timer",
  never: "a wait for a group no script places",
  stuck: "a wait that nothing ended",
  no_orders: "a squad placed without orders",
  never_made: "an object ordered but never made",
  shut_door: "a door ordered shut on the way",
  far_marker: "a marker far from what it is about",
  twin: "one named boss alive twice",
  wipe: "stuck after the party dies",
  unfinished: "a run that reached its time limit",
  compile: "scripts that do not compile",
});
// Not told offline, and said so with every list.
export const NOT_CHECKED = Object.freeze(["a second player who stays behind: the simulated party moves as one"]);

const DOOR = /door|gate|blocker|barrier/i;
// Groups that are usually left without orders on purpose, by their names.
const STAYS = /sniper|turret|anchor|stealth|boss/i;
const DOOR_NEAR = 1.5; // m
const FAR = 40; // m, from the volume's edge
const WIPE_AFTER = 5; // s into each step

const escape = (text) => text.replace(/\W/g, "\\$&");

// The part of a row's name a script says: "phase.sq_a" -> sq_a, "pf_x[0]._squad[1]" -> pf_x.
export function scriptName(rowName) {
  const parts = String(rowName).split(".").map((p) => p.replace(/\[\d+\]/g, ""));
  return parts.findLast((p) => p && !p.startsWith("_")) ?? parts.at(-1);
}

// The world's scripts as lines, comments off, and how to find one.
export function scriptLines(worldDir, world) {
  const files = readWorld(worldDir, world).files.map((f) => ({
    file: `ps4/scripts/56578/${world}/${f.path}`,
    lines: f.text.split(/\r?\n/).map((l) => l.replace(/\s*#.*$/, "")),
  }));
  // The first line that matches the first pattern that matches anywhere; `under` narrows to a phase's own files.
  const find = (patterns, under) => {
    const order = under ? [...files].sort((a, b) => b.file.includes(under) - a.file.includes(under)) : files;
    for (const pattern of patterns) {
      for (const f of order) {
        const at = f.lines.findIndex((l) => pattern.test(l));
        if (at >= 0) return { file: f.file, line: at + 1 };
      }
    }
    return {};
  };
  return { files, find };
}

const WAIT_LINE = /^\s*(sleep_until(_timeout)?\(|(el)?if |while )/;

// Squads every line of the world's scripts only ever asks about: nobody places them.
export function waitedNeverPlaced(files) {
  const declared = new Set(files.flatMap((f) => f.lines.map((l) => /^squad (\w+)$/.exec(l)?.[1])).filter(Boolean));
  const out = [];
  for (const name of declared) {
    const word = new RegExp(`(?<![\\w.])${name}(?![\\w\\[])|\\.${name}(?![\\w\\[])`);
    const uses = files.flatMap((f) => f.lines.flatMap((l, i) => (word.test(l) && !/^(squad|static_array)\b/.test(l) ? [{ file: f.file, line: i + 1, text: l }] : [])));
    // a member of it at work elsewhere (a ship's pilot is placed by itself) brings the group
    const member = new RegExp(`(?<![\\w.])${name}__\\w`);
    const through = files.some((f) => f.lines.some((l) => member.test(l) && !/^squad_member\b/.test(l) && !WAIT_LINE.test(l)));
    if (!through && uses.length > 0 && uses.every((u) => WAIT_LINE.test(u.text))) out.push({ name, file: uses[0].file, line: uses[0].line, code: uses[0].text.trim() });
  }
  return out;
}

// A group's member (`sq_x__boss`) is waited on, and no line places the group: the wait sees a member that never was,
// which a `not alive` wait takes for a dead one. Generous about what places: a call of anything that places, a loop over
// a list, or the group handed on to another name.
export function membersNeverPlaced(files) {
  const all = files.flatMap((f) => f.lines.map((text, i) => ({ file: f.file, line: i + 1, text })));
  const members = new Set(all.map((l) => /^squad_member (\w+?__\w+)/.exec(l.text)?.[1]).filter(Boolean));
  if (!members.size) return [];
  const blocks = []; // { name, body }
  for (const f of files) {
    let block;
    for (const line of f.lines) {
      const start = /^(?:script|def) (\w+)\(/.exec(line);
      if (start) blocks.push((block = { name: start[1], body: "" }));
      else if (/^\S/.test(line)) block = undefined;
      else if (block) block.body += `${line}\n`;
    }
  }
  // the names that place, and those that wait, directly or through another
  const reaching = (direct) => {
    const out = new Set(blocks.filter((b) => direct.test(b.body)).map((b) => b.name));
    for (let more = true; more;) {
      more = false;
      for (const b of blocks) {
        if (!out.has(b.name) && [...out].some((n) => new RegExp(`(?<![\\w.])${n}\\(`).test(b.body))) more = Boolean(out.add(b.name));
      }
    }
    return out;
  };
  const places = reaching(/\.place\(/);
  const waits = reaching(/\bsleep_until/);
  const calls = (names, text) => [...text.matchAll(/(\w+)\(/g)].some((m) => names.has(m[1]));
  const out = [];
  for (const member of members) {
    const full = member.split("__")[0];
    const word = (name) => new RegExp(`(?<![\\w.])${name}(?![\\w])`);
    const wanted = word(member);
    const at = all.filter((l) => wanted.test(l.text) && !/^squad_member\b/.test(l.text) && (WAIT_LINE.test(l.text) || (!/^\S/.test(l.text) && calls(waits, l.text))));
    if (!at.length) continue;
    // one of a set of groups is named `set_0__member`
    const groups = [full, full.replace(/_\d+$/, "")].map(word);
    // a ship's pilot is placed by itself, not with its group
    const alone = all.some(({ text }) => wanted.test(text) && (new RegExp(`${wanted.source}\\.place\\(`).test(text) || (!/^\S/.test(text) && calls(places, text))));
    const placed = alone || all.some(({ text }) => !/^(squad|static_array|squad_member)\b/.test(text) && groups.some((g) => g.test(text))
      && (groups.some((g) => new RegExp(`${g.source}(\\[[^\\]]*\\])?\\.place\\(`).test(text)) || calls(places, text) || /^\s*for \w+ in |^\s*[\w[\]]+\s*=\s*[^=()]*$|\bbind\w*\(/.test(text)));
    if (!placed) for (const l of at) out.push({ name: member, squad: full, file: l.file, line: l.line, code: l.text.trim() });
  }
  return out;
}

// The names of the world's `def`s that wait on something: a call of one holds up whoever calls it.
function waitingDefs(files) {
  const out = new Set();
  for (const f of files) {
    let name;
    for (const line of f.lines) {
      const start = /^def (\w+)\(/.exec(line);
      if (start) name = start[1];
      else if (/^\S/.test(line)) name = undefined;
      else if (name && /\bsleep_until/.test(line)) out.add(name);
    }
  }
  return out;
}

// Steps our linter says end by a timer: an objective the same method closes again, with nothing between that waits.
export function timerSteps(api, worldDir, world, files = scriptLines(worldDir, world).files) {
  const waiting = waitingDefs(files);
  // `feed.announce("…")` is a message, not an objective; a called def may do the waiting.
  const onTimer = (s) => {
    const lines = files.find((f) => f.file.endsWith(`/${s.file.replaceAll("\\", "/")}`))?.lines;
    if (!lines || !/\.(announce|set_active)\(\s*\)/.test(lines[s.line - 1])) return false;
    for (const line of lines.slice(s.line)) {
      if (/\.(finish|clear|set_complete|announce|set_active)\(\s*\)/.test(line) || /^\S/.test(line)) break;
      if ([...line.matchAll(/(?<![\w.])(\w+)\(/g)].some(([, name]) => waiting.has(name))) return false;
    }
    return true;
  };
  return lintWorld(api, worldDir).steps
    .filter((s) => s.class === "timer" && s.objective && s.ended && onTimer(s))
    .map((s) => ({
      kind: "timer", sure: "certain", step: s.method, file: `ps4/scripts/56578/${world}/${s.file.replaceAll("\\", "/")}`, line: s.line,
      text: `${s.receiver ?? "the objective"}.${s.starter}() is closed after ${s.seconds === undefined ? "a sleep" : `${s.seconds} s of sleep`}; nothing the player does is waited for`,
    }));
}

// How far a point is from a volume's edge (0 inside), by its box.
export function fromBox(box, p) {
  const yaw = ((box.yaw ?? 0) * Math.PI) / 180;
  const [dx, dy] = [p[0] - box.c[0], p[1] - box.c[1]];
  const local = [dx * Math.cos(yaw) + dy * Math.sin(yaw), dy * Math.cos(yaw) - dx * Math.sin(yaw), p[2] - box.c[2]];
  return Math.hypot(...local.map((v, i) => Math.max(0, Math.abs(v) - box.h[i])));
}

// Watches a SimClient for what a finding of its own does not say.
function watch(client) {
  const made = new Set();
  const ordered = new Set();
  const shut = new Set();
  const crossed = new Map();
  const far = new Map();
  // Each second: a trigger the step's own `main` names in its wait, with every marker shown far from it.
  const second = client.second.bind(client);
  client.second = () => {
    second();
    const markers = client.markers().filter(([, s]) => s.marker);
    if (markers.length === 0) return;
    for (const wait of client.waits) {
      if (wait.thread !== "main") continue;
      for (const row of client.rows.values()) {
        if ((row.kind !== "trigger" && row.kind !== "monitor") || !new RegExp(`(?<![\\w.])${escape(scriptName(row.name))}\\.`).test(wait.on)) continue;
        const box = client.boxOf(row.key);
        if (!box || far.has(row.key)) continue;
        const [metres, key] = markers.map(([k, s]) => [Math.round(fromBox(box, s.marker)), k]).sort((a, b) => a[0] - b[0])[0];
        if (metres > FAR) far.set(row.key, { metres, objective: client.name(key), step: client.stepName(), wait: wait.on });
      }
    }
  };
  const changed = client.changed.bind(client);
  client.changed = (change) => {
    const { item, kind, state = {} } = change;
    if (kind === "object" || kind === "device") {
      const key = `0x${(item.bundle >>> 0).toString(16).padStart(8, "0")}/${item.typeId}/${item.typeIndex}`;
      if (state.present) made.add(key);
      else if (kind === "object" && !change.initial && state.device) ordered.add(key);
      if (state.device && !change.initial && DOOR.test(client.name(key))) {
        if (state.device.position === 0) shut.add(key);
        else shut.delete(key);
      }
    }
    changed(change);
  };
  const move = client.move.bind(client);
  client.move = () => {
    const from = client.pos;
    move();
    const to = client.pos;
    if (from === to) return;
    for (const key of shut) {
      const at = client.place(key);
      if (!at || crossed.has(key) || Math.abs(at[2] - to[2]) > 3) continue;
      // How near this stretch of the walk passes the door.
      const d = [to[0] - from[0], to[1] - from[1]];
      const length = d[0] ** 2 + d[1] ** 2;
      const along = length ? Math.max(0, Math.min(1, ((at[0] - from[0]) * d[0] + (at[1] - from[1]) * d[1]) / length)) : 0;
      if (Math.hypot(from[0] + along * d[0] - at[0], from[1] + along * d[1] - at[1]) <= DOOR_NEAR) crossed.set(key, client.stepName());
    }
  };
  // A door that opens again later is one the mission means to be shut for a while.
  return {
    neverMade: () => [...ordered].filter((k) => !made.has(k)), far,
    crossedShut: () => [...crossed].filter(([k]) => shut.has(k)),
  };
}

// `open(options)` gives a started SimClient (tools/sandbox.mjs openWorld); `scripts` is the world's script folder.
export async function checkWorld({ world, scripts, api, open, limit = 1800, wipe = true, maps }) {
  const lines = scriptLines(scripts, world);
  const problems = [];
  const seen = new Set();
  const add = (p) => {
    const id = `${p.kind} ${p.key ?? ""} ${p.file ?? ""}:${p.line ?? ""} ${p.step ?? ""}`;
    if (!seen.has(id)) seen.add(id) && problems.push({ world, ...p });
  };
  for (const p of timerSteps(api, scripts, world, lines.files)) add(p);
  for (const n of waitedNeverPlaced(lines.files)) {
    add({ kind: "never", sure: "certain", file: n.file, line: n.line, text: `${n.name} is only ever asked about (${n.code}); no script places it` });
  }

  for (const n of membersNeverPlaced(lines.files)) {
    add({ kind: "never", sure: "certain", file: n.file, line: n.line, text: `${n.name} is waited on (${n.code}), and no script places its group ${n.squad}` });
  }

  const skipped = [];
  const client = await open({ world, scripts, maps, auto: true });
  // before anything can return: scripts that do not compile are a problem with or without content
  for (const error of client.compileErrors ?? []) add({ kind: "compile", sure: "certain", text: String(error).slice(0, 300) });
  if (client.standIn) {
    client.close();
    return { world, map: false, problems, skipped: ["no content export (D1_BUNDLES_DIR): only the script text was checked"] };
  }
  const map = Boolean(client.map);
  if (!map) skipped.push("no map of this world: markers, doors and places were not checked");
  const watched = watch(client);
  let outcome;
  try {
    outcome = client.run(limit);
    if (outcome === "limit") {
      add({ kind: "unfinished", sure: "maybe", step: client.stepName(), ...lines.find([new RegExp(`\\b${escape(client.stepName())}\\b`)], client.stepName()),
        text: `the mission had not ended after ${limit} s of simulation (at ${client.stepName()})` });
    }
    const keyOf = (name) => [...client.rows.values()].find((r) => r.name === name)?.key;
    const where = (key) => {
      const at = key && client.place(key);
      return { ...(key ? { key } : {}), ...(at ? { at } : {}) };
    };
    const say = (name, patterns = []) => lines.find([...patterns, new RegExp(`\\b${escape(scriptName(name))}\\b`)], String(name).split(".")[0]);
    const placing = (name) => say(name, [new RegExp(`\\b${escape(scriptName(name))}\\b.*\\.place\\(`), new RegExp(`\\b${escape(scriptName(name))}\\b.*[,\\]]`)]);

    for (const f of client.findings) {
      if (f.finding === "stuck") {
        const waits = f.waits.filter((w) => w.on);
        const never = waits.flatMap((w) => w.rows).find((r) => /never placed/.test(r));
        const named = never?.split(":")[0] ?? waits.flatMap((w) => w.rows)[0]?.split(" (")[0];
        const on = waits.map((w) => w.on).join("; ");
        add({
          kind: "stuck", sure: never ? "seen" : "maybe", step: f.step,
          ...lines.find(waits.map((w) => new RegExp(`sleep_until\\w*\\(.*${escape(w.on)}`)), f.step), ...where(named && keyOf(named)),
          text: `nothing moved for ${f.seconds} s; waiting: ${on}${never ? ` (${never})` : ""}`,
        });
      } else if (f.finding === "twin") {
        add({ kind: "twin", sure: "maybe", ...placing(f.names[0]), ...where(keyOf(f.names[0])), text: `${f.names.join(" and ")} hold the same named boss and were alive together` });
      }
    }
    for (const [key, f] of watched.far) {
      const name = client.name(key);
      // A goto objective's own trigger away from its own marker is a mismatch; another objective's marker may well be
      // the goal farther on, with this trigger a place on the way.
      const own = name.replace(/\._player_trigger$/, "") === f.objective.replace(/\._player_objective$/, "");
      add({ kind: "far_marker", sure: own ? "seen" : "maybe", step: f.step, ...say(name, [new RegExp(`\\b${escape(scriptName(name))}\\.(is_triggered|test_)`)]), ...where(key),
        text: `the step waits on ${name}, and the nearest marker shown (${f.objective}) is ${f.metres} m from it${own ? "" : ": a goal farther on, or a marker left standing"}` });
    }
    for (const [sessionKey, stat] of client.session.defaultTask?.stats ?? []) {
      if (stat.how !== "no-objective" && stat.how !== "none") continue;
      const [bundle, typeIndex] = String(sessionKey).split(/[:/]/).map(Number);
      const row = [...client.rows.values()].find((r) => r.kind === "squad" && r.bundle === bundle >>> 0 && r.row.typeIndex === typeIndex);
      const name = row?.name ?? stat.name;
      // A dropship flies its own script and takes no task.
      if (row && client.isTransport(row.row)) continue;
      add({ kind: "no_orders", sure: stat.how === "no-objective" ? "seen" : "maybe", ...(STAYS.test(scriptName(name)) ? { likely: "on_purpose" } : {}), ...placing(name), ...where(row?.key),
        text: stat.how === "no-objective" ? `${name} is placed with no objective, so it stands where it spawns` : `${name} has an objective but no task of it` });
    }
    for (const key of watched.neverMade()) {
      const name = client.name(key);
      // A create() somewhere that the run did not reach is not "never".
      const creates = new RegExp(`\\b${escape(scriptName(name))}(\\[[^\\]]*\\])?\\.create\\(`);
      if (lines.files.some((f) => f.lines.some((l) => creates.test(l)))) continue;
      add({ kind: "never_made", sure: "maybe", ...say(name), ...where(key), text: `${name} is given orders but was never there: no create() and not there when its area loads` });
    }
    for (const [key, step] of watched.crossedShut()) {
      const name = client.name(key);
      add({ kind: "shut_door", sure: "maybe", step, ...say(name, [new RegExp(`\\b${escape(scriptName(name))}\\b.*set_device_position\\(0`)]), ...where(key),
        text: `${name} was ordered shut, is never ordered open again, and the walk to the next goal (${step}) goes through it` });
    }
  } finally {
    client.close();
  }

  // A second run in which the party dies once in every step: where only that one hangs, a wipe can be the cause.
  if (wipe && outcome !== "stuck") {
    const again = await open({ world, scripts, maps, auto: true });
    try {
      const died = new Set();
      const entered = again.entered.bind(again);
      again.entered = (m) => {
        entered(m);
        if (!died.has(m.index)) died.add(m.index) && again.later(WIPE_AFTER, () => again.phase === m.index && again.act({ do: "wipe" }));
      };
      if (again.run(limit) === "stuck") {
        const f = again.findings.findLast((x) => x.finding === "stuck");
        add({ kind: "wipe", sure: "maybe", step: f.step, ...lines.find([new RegExp(`\\b${escape(f.step)}\\b`)], f.step),
          text: `with the party dying once in each step the mission hangs at ${f.step}, and without it it does not (waiting: ${f.waits.map((w) => w.on).join("; ")})` });
      }
    } finally {
      again.close();
    }
  }
  problems.sort((a, b) => SURE.indexOf(a.sure) - SURE.indexOf(b.sure) || a.kind.localeCompare(b.kind));
  return { world, map, outcome, problems, skipped };
}
