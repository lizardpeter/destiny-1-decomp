// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every world with a darkness zone, with one hard wipe in every zone phase: played through by the lab assist, and started at each zone
// phase the play-through does not reach, at two moments of the phase. A wipe restarts the
// encounters that wrote in the phase, so what an earlier phase set up is gone unless the script sets it up again. Checked after the
// wipe: a squad placed again has the objective it had (and a task if it had one), and a door, gate, cage or console that was there
// and open on the way in is still there and open. Needs the private content export (D1_BUNDLES_DIR) and skips without it. Offline.

import assert from "node:assert/strict";
import { existsSync, readdirSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const WIPE_AFTER_S = [4, 25]; // into the phase
const SETTLE_S = 40; // after the wipe
const worlds = readdirSync(SCRIPTS, { withFileTypes: true })
  .filter((d) => d.isDirectory() && bundlesPathFor(d.name, process.env) && existsSync(bundlesPathFor(d.name, process.env)))
  .map((d) => d.name)
  .filter((w) => !process.env.WIPE_WORLDS || process.env.WIPE_WORLDS.split(",").includes(w));

// What one world's wipes lose from phase `start` on, `after` seconds into each zone phase.
async function walk(world, start, after, limit = 1500) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const scripts = ScriptSet.fromDir(bs.api, join(SCRIPTS, world));
  if (!scripts.files.some((f) => JSON.stringify(f).includes("@hard_wipe()"))) return { lost: [], zones: [], wiped: [] };
  const synth = synthesiseLifetimeBinders(scripts, bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["squad", "trigger", "interactable", "cinematic", "ready", "destructible"]), seconds: 5 },
    bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: start, scripts: synth.scripts,
  });
  const names = new Map();
  for (const b of bundles.bundles) for (const r of b.rows) names.set(`${b.bundle >>> 0}:${r.typeIndex}`, r.name ?? `${b.bundle.toString(16)}/${r.typeIndex}`);
  const state = { squad: new Map(), object: new Map() };
  const placed = new Map(); // squad -> what it had when first placed
  const lost = new Set();
  let armed = false, done = false, phase, since = 0, atEntry, wiped, t = 0;
  // a thing there, with its device position
  const open = () => new Map([...state.object].filter(([k, s]) => /door|gate|cage|console|placement/i.test(names.get(k)) && s.present !== false).map(([k, s]) => [k, s.device?.position ?? 0]));
  const take = (messages) => {
    for (const m of messages) {
      if (m.type === "phase") { phase = m.name; since = t; atEntry = open(); }
      if (m.type === "hard_wipe_armed") armed = m.armed;
      if (m.type === "activity_complete" || m.type === "ended") done = true;
      for (const c of m.type === "rows" ? m.changes : []) {
        if (c.kind !== "squad" && c.kind !== "object") continue;
        const k = `${c.item.bundle >>> 0}:${c.item.typeIndex}`;
        const last = state[c.kind].get(k);
        state[c.kind].set(k, c.state);
        if (c.kind !== "squad" || c.state.placedAt === undefined || c.state.placedAt === last?.placedAt) continue;
        const now = { objective: c.state.objective ? names.get(`${c.state.objective.bundle >>> 0}:${c.state.objective.typeIndex}`) : undefined, task: c.state.task !== undefined };
        const was = placed.get(k);
        if (!was) placed.set(k, now);
        else if (wiped?.phase === phase) {
          if (was.objective && now.objective !== was.objective) lost.add(`${phase}: ${names.get(k)} placed with objective ${now.objective ?? "none"}, had ${was.objective}`);
          else if (was.task && !now.task) lost.add(`${phase}: ${names.get(k)} placed without a task, had one`);
        }
      }
    }
  };
  let tick = 0;
  const send = (m) => take(session.handle(m));
  send({ type: "start" });
  send({ key: "0", type: "player_spawned" });
  const zones = session.runtime.phases.flatMap((p, i) => (p.hardWipe ? [i] : [])); // built by "start"
  if (!zones.length) return { lost: [], zones, wiped: [] };
  const seen = new Set();
  const gone = () => {
    const now = open();
    for (const [k, position] of wiped.things) {
      if (!now.has(k)) lost.add(`${wiped.phase}: ${names.get(k)} was there, gone after the wipe`);
      else if (position >= 1 && now.get(k) < 1) lost.add(`${wiped.phase}: ${names.get(k)} was open, closed after the wipe`);
    }
    wiped.things = undefined;
  };
  const reached = [];
  while (!done && t < limit) {
    tick += 1;
    t = tick / session.tickHz;
    send({ now: tick, type: "tick" });
    if (armed && !seen.has(phase) && t - since >= after) {
      seen.add(phase);
      // what was there on the way in and still is at the wipe
      const now = open();
      wiped = { phase, at: t, things: new Map([...(atEntry ?? [])].filter(([k]) => now.has(k)).map(([k]) => [k, now.get(k)])) };
      reached.push(session.runtime.phaseIndex);
      send({ type: "hard_wipe" });
      send({ key: "0", type: "player_spawned" });
    }
    if (wiped?.things && t - wiped.at >= SETTLE_S) gone();
  }
  if (wiped?.things) gone();
  return { lost: [...lost], zones, wiped: reached };
}

// Known, not fixed: the two hand-written raid scripts (no generator) drop an earlier section's doors when its script is built again.
const KNOWN = {
  moon_raid_1: ["raid1_lens_bridge_phase: o_door_device_controller was there, gone after the wipe", "raid1_lens_council_phase: no_door_device was there, gone after the wipe"],
  venus_raid_1: ["throne_phase01: o_obvious_door was there, gone after the wipe", "throne_phase01: o_vault_door was there, gone after the wipe"],
};
const skip = worlds.length ? false : "no content export (set D1_BUNDLES_DIR)";

describe("A hard wipe keeps what the party left", { skip }, () => {
  for (const world of worlds) {
    it(world, async () => {
      const lost = new Set();
      for (const after of WIPE_AFTER_S) {
        const played = await walk(world, 0, after);
        const left = played.zones.filter((i) => !played.wiped.includes(i));
        const runs = [played];
        for (const i of left) runs.push(await walk(world, i, after, 200));
        const never = played.zones.filter((i) => !runs.some((r) => r.wiped.includes(i)));
        if (never.length) console.log(`# ${world}: phases ${never.join(", ")} not wiped at ${after} s`);
        for (const r of runs) for (const l of r.lost) lost.add(l);
      }
      assert.deepEqual([...lost], KNOWN[world] ?? []);
    });
  }
});
