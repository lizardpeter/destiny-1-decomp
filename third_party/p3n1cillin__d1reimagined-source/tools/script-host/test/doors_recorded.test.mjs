// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// With D1_AH_SCRIPTS_DEVICE_ROWS=1 each world orders its doors (device rows) in the right phase and never shuts one again.
// Needs the private content export (D1_BUNDLES_DIR) and skips without it. Offline: says nothing about a door in game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// world -> phase -> orders that phase gives, as "<row name>=<position>"
const WORLDS = {
  strike_tracker: {
    gates_southerntides_phase: ["d_door[0]=1", "d_door[1]=1", "d_door[2]=1"],
    fallen_northerntides_phase: ["d_tracker_door=1"],
    boss_tracker_phase: ["d_beam=1", "d_pit_floor=1"],
  },
  quest_hydrogen: { hydrogen_gatehouse_main_phase: ["left_", "right_", ""].map((x) => `hydrogen_gatehouse_main_phase.hydrogen_${x}gatehouse_device=1`) },
  quest_oxygen: { oxygen_gatehouse_outer_main_phase: ["gate_outer_prox_door=1"] },
  // taken effects (not doors); the last two go back to 0
  quest_peekaboo: { exterior_phase: ["taken_fx_device=0.9"], blackout_phase: ["taken_fx_device=0"] },
  quest_helium: { helium_ball_main_phase: ["device_taken_fx=0.9", "device_taken_fx=0"] },
  act_venus_m07_northern_tides: {
    phase_northern_tides_ascend_steps: ["d_tracker_door=1"],
    phase_northern_tides_boss: ["d_tracker_door=1"],
    phase_northern_tides_outro: ["warpgate_large_animated=1"], // two seconds after the boss
  },
  act_moon_m4_uppercitadel: { phase_m4_hellmouth_goto: ["o_gate_exit=1", "o_gate_intro=1", "o_gate_blocker=1"] },
  strike_vampire: { phase_launchtubes_main: ["o_gate_blocker=1"] },
  strike_oyster: { phase_launchtubes_main: ["o_gate_rush=1"] },
  quest_radium: { phase_radium_intro: ["o_door=1", "o_door_core=1", "o_door_minions01=1", "o_door_minions02=1"] },
};

// the device orders of a replay, lab assist releasing the player-only waits, grouped by the phase they were given in
async function orders(world) {
  process.env.D1_AH_SCRIPTS_DEVICE_ROWS = "1";
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const names = new Map(bundles.bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeId}:${r.typeIndex}`, r.name])));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["squad", "trigger", "interactable", "cinematic", "ready"]), seconds: 20 },
    bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0, scripts: synth.scripts,
  });
  const byPhase = {};
  let phase = synth.scripts.activity(world).phases[0].name, ended = false; // the first phase has no message
  const take = (list) => {
    for (const m of list) {
      if (m.type === "phase") phase = m.name;
      ended ||= m.type === "ended";
      // an object row (type 4) has no device change: its order shows in the log
      const logged = m.type === "log" && /((?:o|warpgate)_\S+?)(?: |:|$).*device position ([\d.]+)/.exec(m.text);
      if (logged) (byPhase[phase] ??= []).push(`${logged[1]}=${Number(logged[2])}`);
      if (m.type !== "rows") continue;
      for (const c of m.changes.filter((x) => x.kind === "device")) {
        const name = names.get(`${c.item.bundle >>> 0}:${c.item.typeId}:${c.item.typeIndex}`);
        (byPhase[phase] ??= []).push(`${name}=${Math.round(c.state.position * 1e4) / 1e4}`);
      }
    }
  };
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  for (let tick = 1; tick <= 7200 * session.tickHz && !ended; tick++) take(session.handle({ now: tick, type: "tick" }));
  return byPhase;
}

for (const [world, expected] of Object.entries(WORLDS)) {
  const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(world, process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
  if (skip) console.log(`# doors_recorded ${world} skipped: ${skip}`);
  describe(`${world}'s doors`, { skip }, () => {
    it("are ordered in their phase and not shut again", async () => {
      const got = await orders(world);
      for (const [phase, list] of Object.entries(expected)) {
        for (const order of list) assert.ok(got[phase]?.includes(order), `${phase}: ${order} (got ${got[phase]?.join(", ") || "none"})`);
      }
      const open = new Set();
      for (const order of Object.values(got).flat()) {
        const [name, position] = order.split("=");
        if (!Object.values(expected).flat().includes(`${name}=1`)) continue;
        if (position === "1") open.add(name);
        else assert.ok(!open.has(name), `${name} is shut again`);
      }
    });
  });
}
