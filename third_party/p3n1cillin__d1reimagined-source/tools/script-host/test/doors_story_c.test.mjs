// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The doors the story missions order, with D1_AH_SCRIPTS_DEVICE_ROWS=1: the phase each device row (type 22) is ordered in and the
// position, in the order one run of the live capture shows them (where the moment is inferred, the script says so). The replay needs
// the private content export (D1_BUNDLES_DIR) and skips without it. Offline: says nothing about a door in game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { clientReporter } from "../tools/test-support/client_reports.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// world: phase -> "row=position", in order
const DOORS = {
  mission_topknot: {
    phase_topknot_goto_wall: ["stern_door_device=1", "lz_device=1"],
    phase_topknot_assault_wall: ["catacomb_gate_device=1", "entrance_lure_device=0", "encounter_lure_device=0"],
    phase_topknot_goto_tower: ["entrance_lure_device=1"],
    phase_topknot_assault_tower: ["encounter_lure_device=1", "tower_arena_door_device=1"],
    phase_topknot_henchmen_tower: ["tower_arena_door_device=1", "tower_gateway.gateway_device=0", "tower_gateway.gateway_device=1"],
    phase_topknot_goto_shroud: ["orb_outter_door_device=1"],
    phase_topknot_goto_orb: ["orb_flame_door_device=0.1", "orb_inner_door_device=1", "orb_outter_door_device=1"],
    phase_topknot_deadking_opening_orb: ["orb_inner_door_device=1"],
  },
  mission_toaster: {
    infiltrate_breech_phase: ["lz_device=1", "stern_door_device=1"],
    assassinate_hold_phase: ["deck_door_device=0", "breech_door_device=1", "bay1_door_device=1", "hanger1_door_device=1", "hanger2_door_device=1"],
    infiltrate_deck_phase: [
      "breech_door_device=1", "bay1_door_device=1", "hanger1_door_device=1", "hanger2_door_device=1", "deck_door_device=1",
      "command_door_device=1", "hull_door_device=1",
    ],
    defend_deck_phase: ["command_door_device=1", "hull_door_device=1", "deck_door_device=1"],
  },
  mission_omen: {
    goto_hold_phase: ["breech_door_device=1", "goto_hold_phase.stern_door_device=1"],
    use_hold_computer_phase: ["use_hold_computer_phase.wall_door_device=0", "bow_door_device=0", "breech_door_device=1", "use_hold_computer_phase.wall_door_device=1"],
    goto_wall_phase: ["bow_door_device=1"],
    activate_rupture_phase: ["bow_door_device=1"],
    contain_rupture_phase: ["pf_gateway.gateway_device=0"],
    kill_gatekeeper_phase: ["pf_gateway.gateway_device=1"],
  },
  mission_destroyer: {
    goto_block_phase: ["lz_device=1", "stern_door_device=1", "bow_door_device=1", "catacomb_gate_device=1"],
    recon_core_phase: ["catacomb_gate_device=1"],
    contain_block_phase: ["catacomb_gate_device=1"],
  },
  mission_microwave: {
    airfield_phase: ["base_door_device=1", "arena_door_device=1", "base_transition_door_device=1"],
    base_entrance_phase: ["base_transition_door_device=1", "arena_door_device=1"],
    base_boss_phase: ["arena_door_device=1"],
  },
  // the elevator's ride waits on its monitors, which the replay's assist releases; how often the car goes round in the replay is not asserted
  mission_elevator: {
    gantry_ball_phase: [
      "hangar_door_device_v2=1", "specops_ball_elevator_a.d_door_bottom=1", "specops_ball_elevator_b.d_door_bottom=1",
      "specops_ball_elevator_c.d_door_bottom=1", "ball_panels_device=0", "fallen_crate_device=0",
      "specops_ball_elevator_b.d_elevator=1", "specops_ball_elevator_b.d_door_top=1", "specops_ball_elevator_b.d_elevator=0",
    ],
    boss_ball_phase: ["ball_panels_device=1"],
    get_item_ball_phase: ["fallen_crate_device=1"],
  },
};

// No door is ordered shut once it has stood open; the lures block nothing and the lift car goes both ways.
const MAY_CLOSE = /lure|\.d_elevator$/;

async function ordered(world) {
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
  const out = {};
  let phase = session.loaded().phase;
  let done = false;
  const reporter = clientReporter(session, bundles);
  const take = (messages) => {
    for (const m of messages) {
      if (m.type === "phase") phase = m.name;
      if (m.type === "activity_complete") done = true;
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind !== "device") continue;
        const key = `${c.item.bundle >>> 0}:${c.item.typeId}:${c.item.typeIndex}`;
        (out[phase] ??= []).push(`${names.get(key)}=${Math.round(c.state.position * 100) / 100}`);
      }
    }
  };
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  for (let tick = 1; !done && tick <= 7200 * session.tickHz; tick++) {
    const messages = session.handle({ now: tick, type: "tick" });
    take(messages);
    reporter.observe(messages);
  }
  assert.ok(done, "the replay completes the activity");
  return out;
}

for (const [world, expected] of Object.entries(DOORS)) {
  const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(world, process.env) ? `no content export of ${world} (set D1_BUNDLES_DIR)` : false;
  if (skip) console.log(`# ${world} doors skipped: ${skip}`);
  describe(`the doors of ${world}`, { skip }, () => {
    it("orders them in their phases", async () => {
      const got = await ordered(world);
      const open = new Set();
      for (const order of Object.values(got).flat()) {
        const [name, position] = order.split("=");
        if (Number(position) > 0) open.add(name);
        else assert.ok(!open.has(name) || MAY_CLOSE.test(name), `${name} is ordered shut after it opened`);
      }
      // the lift goes round as often as the replay runs: keep each order the first time it is given
      if (world === "mission_elevator") {
        const seen = new Set();
        for (const [phase, list] of Object.entries(got)) {
          got[phase] = list.filter((order) => !seen.has(order) && seen.add(order));
          if (!got[phase].length) delete got[phase];
        }
      }
      assert.deepEqual(got, expected);
    });
  });
}

// Cayde's Stash's lift, driven by the monitors' reports alone (no assist): the gantry phase starts the ride's thread.
const LIFT = "mission_elevator";
const liftSkip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(LIFT, process.env) ? `no content export of ${LIFT} (set D1_BUNDLES_DIR)` : false;

async function lift() {
  process.env.D1_AH_SCRIPTS_DEVICE_ROWS = "1";
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(LIFT, process.env));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, LIFT)), bundles);
  const session = await ActivitySession.create({
    activity: LIFT, assist: { kinds: new Set(), seconds: 20 }, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(),
    phaseIndex: 1, scripts: synth.scripts,
  });
  const ball = bundles.bundles.find((b) => b.rows.some((r) => r.name === "specops_ball_elevator_b.d_elevator"));
  const row = (name) => ball.rows.find((r) => r.name === `specops_ball_elevator_b.${name}`);
  const log = []; // "row=position"
  let tick = 0;
  const take = (messages) => {
    for (const m of messages) {
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind !== "device" || c.item.bundle >>> 0 !== ball.bundle >>> 0) continue;
        for (const name of ["d_elevator", "d_door_top"]) {
          if (c.item.typeIndex === row(name).typeIndex && c.item.typeId === row(name).typeId) log.push(`${name}=${c.state.position}`);
        }
      }
    }
  };
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  const wait = (seconds) => {
    for (const end = tick + seconds * session.tickHz; tick < end;) take(session.handle({ now: ++tick, type: "tick" }));
  };
  const stand = (monitor, count) => take(session.handle({ type: "player_monitor", bundle: ball.bundle >>> 0, typeIndex: row(monitor).typeIndex, count }));
  wait(2);
  return { log, stand, wait };
}

describe("Cayde's Stash's lift", { skip: liftSkip }, () => {
  it("goes up, opens the upper door and comes back once the top is empty", async () => {
    const { log, stand, wait } = await lift();
    stand("pm_bottom", 1);
    wait(8);
    assert.deepEqual(log, ["d_elevator=1"]);
    stand("pm_bottom", 0);
    stand("pm_top", 1);
    wait(10);
    stand("pm_top", 0);
    wait(8);
    assert.deepEqual(log, ["d_elevator=1", "d_door_top=1", "d_elevator=0"]);
  });

  it("stays down when the player steps off before it leaves", async () => {
    const { log, stand, wait } = await lift();
    stand("pm_bottom", 1);
    wait(1);
    stand("pm_bottom", 0);
    wait(30);
    assert.deepEqual(log, []);
    stand("pm_bottom", 1);
    wait(8);
    assert.deepEqual(log, ["d_elevator=1"]);
  });

  it("comes back when the top is never reached, and leaves travel time before it goes up again", async () => {
    const { log, stand, wait } = await lift();
    stand("pm_bottom", 1);
    wait(8);
    wait(90);
    assert.deepEqual(log, ["d_elevator=1", "d_elevator=0"]);
    wait(50);
    assert.deepEqual(log, ["d_elevator=1", "d_elevator=0"]);
    wait(20);
    assert.deepEqual(log, ["d_elevator=1", "d_elevator=0", "d_elevator=1"]);
  });
});
