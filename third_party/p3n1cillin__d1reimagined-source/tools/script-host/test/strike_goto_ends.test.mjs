// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The other strike worlds (strike_*): a phase whose only objective ends at a place (a player trigger) ends when the party reaches that
// place, whether or not the encounter beside it has been cleared (our rule, inferred from the objective ending in a trigger row and
// from the tester runs of 16 Dec). The replay answers triggers, interactions, cinematics and the ready check, and is NOT asked about
// squads, so nothing in the encounter ever dies. Each case starts at the phase (index = mission number - 1) and expects the next one
// to begin. The Sunless Cell case replays the order of events of the tester's run with a "client" that reports every placed squad
// alive and 30 s later gone. Offline: no emulator, no client. Needs the private content export (D1_BUNDLES_DIR) and a built
// BullShcript checkout; skips without them.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// [world, index of the phase that must end at its place, what it is]
const CASES = [
  ["strike_pandora", 0, "pf_objective_block (the block's squads beside it)"],
  ["strike_overlord", 0, "pf_enter_hold (the bay beside it)"],
  ["strike_overlord", 3, "pf_enter_deck (the deck beside it)"],
  ["strike_kingpin", 5, "pf_obj_goto_boss (the outer reactor beside it)"],
  ["strike_oyster", 2, "eye objective (the eye fight beside it)"],
  ["strike_oyster", 3, "bay objective (the bay fight beside it)"],
  ["strike_oyster", 5, "depot objective (the chase beside it)"],
  ["strike_turtle_dlc03", 2, "lower citadel entrance (the hall beside it)"],
  ["strike_turtle_dlc03", 3, "push through the hall (the Fallen beside it)"],
  ["strike_reliquary", 4, "crypt objective (the fodder beside it)"],
];

const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor("strike_pandora", process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
if (skip) console.log(`# strike_goto_ends skipped: ${skip}`);

const SECONDS = 600; // ours: replay budget in script seconds

async function indexesReached(world, from) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 20 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    phaseIndex: from,
    scripts: synth.scripts,
  });
  const seen = [];
  const take = (out) => seen.push(...out.filter((m) => m.type === "phase").map((m) => m.index));
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  for (let tick = 1; tick <= SECONDS * session.tickHz; tick++) take(session.handle({ now: tick, type: "tick" }));
  return seen;
}

describe("strike worlds: a phase that ends at a place ends there without the encounter being cleared", { skip }, () => {
  for (const [world, from, what] of CASES) {
    it(`${world} phase ${from}: ${what}`, async () => {
      const seen = await indexesReached(world, from);
      assert.ok(seen.includes(from + 1), `${world}: phase ${from + 1} begins once the place trigger fires (phases seen: ${seen})`);
    });
  }
});

// The Sunless Cell (strike_pandora, 16 Dec): the party reached the block and walked on while the first squads fought; the triggers of the
// block's later groups were reported while the script was still waiting for the fight, and the first of them (the door) was never
// reported after the script armed it. Here the door trigger is reported during the first fight and the later two before it ends.
async function sunless(fires) {
  const bs = await loadBullshcript();
  const world = "strike_pandora";
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["interactable", "cinematic", "ready"]), seconds: 20 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    phaseIndex: 0,
    scripts: synth.scripts,
  });
  const byKey = new Map();
  const byName = new Map();
  for (const b of bundles.bundles) {
    for (const r of b.rows) {
      byKey.set(`${b.bundle >>> 0}:${r.typeIndex}`, r);
      if (!byName.has(r.name) || (b.bundle >>> 0) === 0x62f33e56) byName.set(r.name, { bundle: b.bundle, ...r });
    }
  }
  const plans = new Map();
  const placed = [];
  const phases = [];
  const take = (out) => {
    for (const m of out) {
      if (m.type === "phase") phases.push(m.index);
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind !== "squad" || !(c.state.bodies > 0)) continue;
        const key = `${c.item.bundle >>> 0}:${c.item.typeIndex}`;
        if (plans.has(key)) continue;
        placed.push(byKey.get(key).name);
        plans.set(key, [{ at: session.runtime.now + 30, count: 0 }]); // ours: a squad is reported alive, and 30 s later gone
        take(session.handle({ bundle: c.item.bundle, count: 1, type: "squad_alive", type_index: c.item.typeIndex }));
      }
    }
  };
  take([...session.handle({ type: "start" }), ...session.handle({ key: "0", type: "player_spawned" })]);
  const list = [...fires];
  for (let tick = 1; tick <= 900 * session.tickHz; tick++) {
    while (list.length && list[0][0] * session.tickHz <= tick) {
      const row = byName.get(list.shift()[1]);
      take(session.handle({ bundle: row.bundle, type: "trigger", type_index: row.typeIndex }));
    }
    take(session.handle({ now: tick, type: "tick" }));
    for (const [key, steps] of plans) {
      while (steps.length && steps[0].at <= session.runtime.now) {
        const [bundle, typeIndex] = key.split(":").map(Number);
        take(session.handle({ bundle, count: steps.shift().count, type: "squad_alive", type_index: typeIndex }));
      }
    }
  }
  return { placed, phases };
}

describe("The Sunless Cell: triggers reported during a fight are not forgotten", { skip }, () => {
  it("the block's groups are placed one after the other when the party passed their triggers during the first fight", async () => {
    const r = await sunless([
      [10, "pandora_block_goto_phase.pf_objective_block._player_trigger"],
      [20, "pt_open_door"],
      [55, "pt_spawn_thrall"],
      [112, "pt_second_spawn"],
      [130, "pt_reinforce"],
    ]);
    for (const sq of ["sq_rabbit", "sq_thrall_from_soup", "sq_troopers1", "sq_reinf_left"]) assert.ok(r.placed.includes(sq), `${sq} is placed (placed: ${r.placed})`);
    assert.ok(r.phases.includes(1), `the phase ended at the block (phases seen: ${r.phases})`);
  });
});
