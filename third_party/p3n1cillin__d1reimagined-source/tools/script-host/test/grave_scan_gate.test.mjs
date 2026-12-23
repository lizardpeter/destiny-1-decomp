// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The World's Grave (act_moon_m3_lowercitadel, activity 176): the final scan (the interaction objective and its console) is armed
// when the Strength kill objective is done, which is when the load is dead OR a player has reached the objective volume (pt_obj
// with tv_obj). A tester found it appeared only once every enemy of the load was dead. Stand-in, ours: the rows do not say what
// ends the kill or where the scan room is. The defence squad (sq_m3_rear) is placed as the scan starts, so while it runs. The
// text tests need nothing private; the replay needs the content export (D1_BUNDLES_DIR) and skips without it. Offline: the lab
// assist in a script replay, here without the squad assist, so no squad is ever reported dead. Not seen in game.

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const SCRIPTS = resolve(HERE, "../../../ps4/scripts/56578");
const W = "act_moon_m3_lowercitadel";
const ENC = "enc_strength_m3";
const read = (f) => readFileSync(join(SCRIPTS, W, "es", W, W, f), "utf8");

describe("script text", () => {
  it("the kill objective finishes on the load being dead or the objective trigger, not on the load alone", () => {
    const p = read(`${W}_mission3.esp`);
    assert.match(p, new RegExp(`sleep_until\\(${ENC}\\.kill_gate_open\\(\\)\\)\\n    pf_objective_kill\\.finish\\(\\)`));
    assert.ok(!p.includes(`sleep_until(${ENC}.kill_cleared())`), "no wait on the whole load alone");
    const t = read(`${ENC}.es`);
    assert.match(t, /^trigger_volume tv_obj$/m);
    assert.match(t, /^player_trigger pt_obj bind\(tv_obj\)$/m);
    assert.match(t, /def kill_gate_open\(\):\n    return kill_done or pt_obj\.is_triggered\(\)/);
    assert.match(t.replace(/\n# /g, " "), /Stand-in \(ours\): the kill is over when the guards are dead or a player has reached the objective volume/);
  });
  it("the defence squad is placed on its task in the defence timeline, before the scan is waited on", () => {
    const t = read(`${ENC}.es`);
    const body = t.slice(t.indexOf("script scan_run():"), t.indexOf("def spec_ops_up"));
    assert.ok(body.indexOf('field(sq_m3_rear, "0x4EA73E1E")') > body.indexOf("o_m3_console_cage.create()"));
    const p = read(`${W}_mission4.esp`);
    assert.ok(p.indexOf(`${ENC}.begin_interact()`) < p.indexOf("sleep_until(pf_obj_strength_interact_place.used())"));
  });
});

const exportPath = bundlesPathFor(W, process.env);
const skip = exportPath ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

describe("The World's Grave on the content export", { skip }, () => {
  it("arms the scan and places the defence squad while no squad is ever reported dead", async () => {
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(exportPath);
    const names = new Map();
    for (const b of bundles.bundles) for (const r of b.rows) names.set(`${b.bundle}:${r.typeIndex}`, r.name);
    const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
    const session = await ActivitySession.create({
      activity: W,
      assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 20 }, // ours: no squad assist
      bs,
      bundles,
      emit: () => undefined,
      incidents: IncidentTable.load(),
      phaseIndex: 2, // phase_strength: the earlier phases wait on squads
      scripts: synth.scripts,
    });
    const events = [];
    const take = (out) => {
      for (const m of out) {
        if (m.type === "phase") events.push(`phase:${m.name}`);
        if (m.type !== "rows") continue;
        for (const c of m.changes) {
          const n = names.get(`${c.item.bundle}:${c.item.typeIndex}`);
          if (c.kind === "object" && c.state?.device) events.push(`device:${n}:${c.state.device.position}`);
          if (c.kind === "squad" && c.state?.placedAt !== undefined) events.push(`placed:${n}`);
        }
      }
    };
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    for (let tick = 1; tick <= 1500 * session.tickHz; tick++) take(session.handle({ now: tick, type: "tick" }));
    const at = (e) => events.indexOf(e);
    assert.ok(at("placed:sq_m3_guard_rear") > 0, "the load is placed");
    assert.ok(at("phase:phase_strength_b") > at("placed:sq_m3_guard_rear"), "the scan phase begins after the load is placed, with the load still standing");
    assert.ok(at("device:o_m3_console_scan:0.30000001192092896") > at("phase:phase_strength_b"), "the scan console starts moving with the scan");
    assert.ok(at("placed:sq_m3_rear") > at("device:o_m3_console_scan:0.30000001192092896"), "the defence squad is placed while the scan runs");
    assert.ok(at("device:o_m3_console_scan:1") > at("placed:sq_m3_rear"), "the scan is done after the defence squad is placed");
  });
});
