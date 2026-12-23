// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The World's Grave (act_moon_m3_lowercitadel, activity 176): the defence ends when the console's scan finishes (its device
// position reaches 1, as in the 56578 reference), not when sq_m3_rear falls. The scan's length is the reference's timeline (77 s from the use, 76 from the
// console's first move). The text tests need nothing private; the replay needs the content export (D1_BUNDLES_DIR) and skips
// without it. Offline: synthetic squad reports and the lab assist. Not seen in game.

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
  it("the defence waits on the console's position, completes the activity, and nothing waits on a squad", () => {
    const p = read(`${W}_mission4.esp`);
    const at = (s) => p.indexOf(s);
    assert.ok(at(`sleep_until(${ENC}.scan_done())`) > at("pf_obj_strength_defend.announce()"));
    assert.ok(at("pf_obj_strength_defend.finish()") > at(`sleep_until(${ENC}.scan_done())`));
    assert.ok(at("set_activity_complete()") > at("pf_obj_strength_defend.finish()"));
    assert.ok(at("set_device_position(0.3)") > at("pf_obj_strength_interact.finish()") && at("set_device_position(0.3)") < at(`${ENC}.begin_defend()`));
    assert.ok(at("sleep(1)\n    pf_obj_strength_interact_place._object.set_device_position(1)") > at("set_activity_complete()"));
    assert.ok(!p.includes("rear_cleared") && !p.includes("kill_cleared"));
    const t = read(`${ENC}.es`);
    assert.match(t, /def scan_done\(\):\n    return o_m3_console_scan\.get_device_position\(\) >= 1/);
    assert.ok(!t.includes("rear_done"), "no flag set by the rear squad");
    assert.ok(!t.includes("SCAN_SECONDS") && !t.includes("grave: scan"), "no stand-in clock");
    assert.match(readFileSync(join(SCRIPTS, W, "es", W, `${W}_interact.esu`), "utf8"), /def arm\(\):\n    _use\.clear\(\)\n    _object\.create\(\)/);
    assert.ok(!/set_activity_complete/.test(read(`${W}_mission5.esp`).replace(/#.*$/gm, "")), "the last phase does not complete the activity");
  });
});

const exportPath = bundlesPathFor(W, process.env);
const skip = exportPath ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

describe("The World's Grave defence on the content export", { skip }, () => {
  it("killing sq_m3_rear alone does not complete the mission; the finished scan does", async () => {
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(exportPath);
    const names = new Map();
    for (const b of bundles.bundles) for (const r of b.rows) names.set(`${b.bundle}:${r.typeIndex}`, r.name);
    const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
    const session = await ActivitySession.create({
      activity: W,
      assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 5 }, // ours: no squad assist
      bs,
      bundles,
      emit: () => undefined,
      incidents: IncidentTable.load(),
      phaseIndex: 3, // phase_strength_b
      scripts: synth.scripts,
    });
    const hz = session.tickHz;
    let tick = 0;
    const events = []; // [seconds, text]
    let rear;
    const take = (out) => {
      for (const m of out) {
        if (m.type === "activity_complete") events.push([tick / hz, "complete"]);
        if (m.type === "log") events.push([tick / hz, `log:${m.text}`]);
        if (m.type !== "rows") continue;
        for (const c of m.changes) {
          const n = names.get(`${c.item.bundle}:${c.item.typeIndex}`);
          if (c.kind === "squad" && n === "sq_m3_rear" && c.state?.bodies > 0) {
            rear = { item: c.item, n: c.state.bodies };
            events.push([tick / hz, "rear placed"]);
          }
          if (c.kind === "object" && n === "o_m3_console_scan" && c.state?.device) events.push([tick / hz, `scan:${c.state.device.position}`]);
        }
      }
    };
    const step = (seconds) => {
      for (let i = 0; i < seconds * hz; i += 1) take(session.handle({ now: ++tick, type: "tick" }));
    };
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    step(30);
    assert.ok(rear, "sq_m3_rear is placed with the scan");
    const scanStart = events.find((e) => e[1] === `scan:${Math.fround(0.3)}`)[0];
    take(session.handle({ bundle: rear.item.bundle, count: rear.n, type: "squad_alive", type_index: rear.item.typeIndex }));
    for (let n = rear.n; n > 0; n -= 1) {
      take(session.handle({ id: 1825, type: "incident" }));
      step(1);
      take(session.handle({ bundle: rear.item.bundle, count: n - 1, type: "squad_alive", type_index: rear.item.typeIndex }));
    }
    const killedAt = tick / hz;
    step(30);
    assert.ok(!events.some((e) => e[1] === "complete"), "the rear squad's death does not complete the mission");
    step(200);
    const done = events.find((e) => e[1] === "complete");
    assert.ok(done, "the mission completes once the scan has finished");
    const full = events.find((e) => e[1] === "scan:1");
    assert.ok(full && done[0] >= full[0], "the completion follows the console reaching 1");
    assert.ok(full[0] - scanStart >= 70 && full[0] - scanStart <= 82, `the scan lasts about 76 s (${full[0] - scanStart})`);
    assert.ok(full[0] > killedAt, "the scan ended after the squad's death");
    console.log(`# replay: scan:0.3 ${scanStart.toFixed(0)} s, rear dead ${killedAt.toFixed(0)} s, scan:1 ${full[0].toFixed(0)} s, complete ${done[0].toFixed(0)} s`);
  });
});
