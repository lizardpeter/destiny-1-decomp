// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Portal worlds: a phase whose objective ends at a place (a player trigger) ends when the party reaches that place, whether or not the
// encounter beside it has been cleared (our rule, inferred from the objective ending in a trigger row and from a tester's run of
// Winter's Run, where the den's squads were never reported dead and the phase never ended). The replay answers triggers, interactions,
// cinematics and the ready check, and is NOT asked about squads (no "squad" kind), so nothing in the encounter ever dies. Each case
// starts at the phase and expects the next one to begin. Offline: no emulator, no client. Needs the private content export (D1_BUNDLES_DIR)
// and a built BullShcript checkout; skips without them.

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
  ["venus_portal_2", 1, "pf_goto_dock (den fight beside it)"],
  ["venus_portal_2", 4, "pf_goto_technogod (back-of-dock fight beside it)"],
  ["venus_portal_2_redux", 1, "pf_goto_dock (den fight beside it)"],
  ["venus_portal_2_redux", 4, "pf_goto_technogod (back-of-dock fight beside it)"],
  ["mars_portal_3_com01", 0, "pf_objective_gate (hypogeum entry fight beside it)"],
  ["mars_portal_3_com01", 2, "pf_objective_gate (upper garden climb fight beside it)"],
];

const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor("venus_portal_2", process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
if (skip) console.log(`# portal_goto_ends skipped: ${skip}`);

const SECONDS = 400; // ours: replay budget in script seconds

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

describe("portal worlds: a phase that ends at a place ends there without the encounter being cleared", { skip }, () => {
  for (const [world, from, what] of CASES) {
    it(`${world} phase ${from}: ${what}`, async () => {
      const seen = await indexesReached(world, from);
      assert.ok(seen.includes(from + 1), `${world}: phase ${from + 1} begins once the place trigger fires (phases seen: ${seen})`);
    });
  }
});
