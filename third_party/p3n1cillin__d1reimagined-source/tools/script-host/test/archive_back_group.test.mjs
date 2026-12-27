// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Archive's kill-fallen objective: the upper sniper and the back squad are placed with a task, so they come to the fight,
// and the phase goes on (the script waits for nothing from the sniper). A replay on the content export (skipped without it) in which no
// squad is ever sensed or engaged; the lab assist stands in for the deaths. It says nothing about what a squad does in game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const W = "act_venus_m05_vault";
const FOLDER = join(resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578"), W);
const AR = 0x419dfb5d;
const skip = bundlesPathFor(W, process.env) ? false : "no content export (set D1_BUNDLES_DIR)";

describe("The Archive's back squad and upper sniper", { skip }, () => {
  it("are placed with their recorded tasks, and the phase goes on to the vault", async () => {
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(bundlesPathFor(W, process.env));
    const rows = bundles.bundles.find((b) => b.bundle >>> 0 === AR).rows;
    const names = new Map(rows.filter((r) => ["sq_back_mc", "sq_upper_sniper"].includes(r.name)).map((r) => [r.typeIndex, r.name]));
    const tasks = rows.find((r) => r.name === "obj_archive_amb1").tasks;
    const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles);
    const session = await ActivitySession.create({
      activity: W,
      assist: { kinds: new Set(["squad", "trigger", "interactable", "cinematic", "ready"]), seconds: 20 }, // ours
      bs,
      bundles,
      emit: () => undefined,
      incidents: IncidentTable.load(),
      phaseIndex: 0,
      scripts: synth.scripts,
    });
    session.handle({ type: "start" });
    session.handle({ key: "0", type: "player_spawned" });
    const placed = new Map();
    const phases = [];
    for (let tick = 1; tick <= 600 * session.tickHz && !phases.includes("phase_goto_vault"); tick++) {
      for (const m of session.handle({ now: tick, type: "tick" })) {
        if (m.type === "phase") phases.push(m.name);
        if (m.type !== "rows") continue;
        for (const c of m.changes) {
          const name = c.kind === "squad" && c.item.bundle >>> 0 === AR && names.get(c.item.typeIndex);
          if (name && c.state.bodies > 0) placed.set(name, [c.state.task, c.state.taskInfluencer]);
        }
      }
    }
    const want = (hash) => {
      const i = tasks.findIndex((t) => t.name >>> 0 === hash);
      return [i, tasks[i].influencer];
    };
    assert.deepEqual(placed.get("sq_upper_sniper"), want(0x9ff81187));
    assert.deepEqual(placed.get("sq_back_mc"), want(0x5dd69983));
    assert.ok(phases.includes("phase_goto_vault"), phases.join(" "));
  });
});
