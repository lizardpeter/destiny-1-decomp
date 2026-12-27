// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// #1291: King of the Mountain's tram waits for a player aboard. A player who boards late, or steps out before the second look, does
// not lose it. The replay needs the private content export (D1_BUNDLES_DIR) and skips without it. Offline: says nothing about the game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const WORLD = "mission_pug";
const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578", WORLD);
const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(WORLD, process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
if (skip) console.log(`# pug_tram skipped: ${skip}`);

describe("King of the Mountain: the tram leaves with a player aboard", { skip }, () => {
  it("waits with no time limit, and again if the player left before the second look", async () => {
    process.env.D1_AH_SCRIPTS_DEVICE_ROWS = "1";
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(bundlesPathFor(WORLD, process.env));
    const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, SCRIPTS), bundles);
    const session = await ActivitySession.create({
      activity: WORLD,
      assist: { kinds: new Set(["squad", "cinematic", "ready"]), seconds: 20 },
      bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0, scripts: synth.scripts,
    });
    const phase = bundles.bundles.find((b) => b.bundle >>> 0 === bs.api.fnv1(WORLD) >>> 0);
    const logs = [];
    const take = (out) => logs.push(...out.filter((m) => m.type === "log").map((m) => m.text));
    let tick = 0;
    const run = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) take(session.handle({ now: ++tick, type: "tick" })); };
    const enter = (name) => take(session.handle({ type: "trigger", bundle: phase.bundle, type_index: phase.rows.find((r) => r.name === `phase_intro_to_gondola.${name}`).typeIndex, key: "0" }));
    const ordered = () => logs.filter((l) => l.includes("device position 1 ")).length;
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    run(60);
    enter("pt_gondola_approach");
    run(5);
    enter("pt_gondola_broken");  // at the tram, not in it
    run(600);
    assert.equal(ordered(), 0, "nobody in the cabin: no order, however long");
    enter("pt_gondola");  // boards late
    run(5);
    assert.equal(ordered(), 0, "the others have time to board");
    run(120);  // gone before the second look (no further report)
    assert.equal(ordered(), 0, "the player left: still waiting");
    enter("pt_gondola");  // back in the cabin (or, for a player who never left, the client's report as the trigger is armed again)
    run(30);
    assert.equal(ordered(), 1, "the tram leaves");
    delete process.env.D1_AH_SCRIPTS_DEVICE_ROWS;
  });
});
