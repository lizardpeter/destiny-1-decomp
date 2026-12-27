// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A squad the client reported alive and then at 0 reads as gone by alive_count() too, not only by the shared squad wait: the subway's warp
// gates ask their squad directly (destroyed()), and held "Destroy the Gates" for ever with all five down (D1_AH_SCRIPTS_SQUAD_COUNTS=1,
// named squads, no SQUAD_CELLS: a tester's run). Offline, synthetic reports: nothing here says it works in game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const W = "act_mars_m06_subway";
const FOLDER = join(resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578"), W);
const skip = !findBullshcript() ? "no built BullShcript checkout" : !bundlesPathFor(W) ? "no content export (set D1_BUNDLES_DIR)" : false;

describe("the warp gates read their squad's death", { skip }, () => {
  it("ends Destroy the Gates when the client reports the five gate squads alive and then at 0", async () => {
    const knobs = ["D1_AH_SCRIPTS_SQUAD_COUNTS", "D1_AH_SCRIPTS_NAMED_SQUADS", "D1_AH_SCRIPTS_MEMBER_STATES"];
    const was = knobs.map((k) => process.env[k]);
    for (const k of knobs) process.env[k] = "1";
    try {
      const bs = await loadBullshcript();
      const bundles = readBundlesFile(bundlesPathFor(W));
      const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles);
      const s = await ActivitySession.create({ activity: W, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 6, scripts });
      const rows = bundles.bundles.flatMap((b) => b.rows.map((r) => ({ ...r, bundle: b.bundle })));
      const tell = (type, name, more) => {
        const r = rows.find((x) => x.name === name);
        assert.ok(r, name);
        s.handle({ type, bundle: r.bundle, type_index: r.typeIndex, ...more });
      };
      const run = (seconds) => { for (let i = 0; i < seconds * s.tickHz; i++) s.handle({ now: s.ticks + 1, type: "tick" }); };
      const main = () => s.runtime.debugSnapshot().threads.find((t) => t.name === "main")?.waitingOn;
      s.handle({ type: "start" });
      s.handle({ key: "0", type: "player_spawned" });
      run(2);
      const gates = [1, 2, 3, 4, 5].map((n) => `pf_warp_gate${n}._squad`);
      for (const g of gates) {
        if (g !== gates[4]) tell("actor_state", `${g}__gate`, { generation: 1, cookie: 0, pc: 0, heartbeat: 0, failed: false });
        // gate 5's guard is killed before its first live count: the client only ever counts 0, but its state says it stood
        tell("squad_alive", g, { count: g === gates[4] ? 0 : 1 });
      }
      tell("squad_state", gates[4], { state: 2 });
      tell("trigger", "pt_warpgate3and4and5");
      run(90);
      assert.match(main(), /gates_cleared/, "held while the gates stand");
      for (const g of gates) {
        if (g !== gates[4]) tell("actor_state", `${g}__gate`, { generation: 1, cookie: 0, pc: 0, heartbeat: 0, failed: true });
        tell("squad_alive", g, { count: 0 });
      }
      tell("squad_state", gates[4], { state: 1 });
      run(10);
      assert.match(main(), /clear_cleared/);
      // the last squad refills: its report never ends, and the clear does not wait for it beyond 60 s
      tell("squad_alive", "sq_warpgate5_support_infinite", { count: 1 });
      run(30);
      assert.match(main(), /clear_cleared/);
      run(45);
      assert.doesNotMatch(main() ?? "", /clear_cleared/);
    } finally {
      knobs.forEach((k, i) => { if (was[i] === undefined) delete process.env[k]; else process.env[k] = was[i]; });
    }
  });
});
