// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The consoles' device positions: a part position when a console is used and 1 when the Ghost's scan is done. The script
// text, and a replay of two missions on the content export (skipped without it): nothing here says a Ghost appears in game.

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const W = "act_venus_m01_engineering";
const read = (f) => readFileSync(resolve(SCRIPTS, W, "es", W, f), "utf8").replaceAll("\r\n", "\n");

describe("A Stranger's Call's sensors", () => {
  it("scan from the use, then their cages open, then the objective finishes", () => {
    const t = read(`${W}/${W}_mission2.esp`);
    let at = 0;
    for (const s of ["sensor01_used()", "sensor01_scan()", "sleep(18)", "open_cage_a()", "pf_sensor01.finish()",
      "sensor02_used()", "sensor02_scan()", "sleep(11)", "open_cage_b()", "pf_sensor02.finish()"]) {
      const next = t.indexOf(s, at);
      assert.ok(next >= at, s);
      at = next;
    }
  });
  it("order the part position and then 1, with both cages made shut as the first sensor is armed", () => {
    assert.match(read(`${W}_interact.esu`), /set_device_position\(scan_part\)\n    sleep\(scan_seconds\)\n    _object\.set_device_position\(1\)/);
    const b = read(`${W}/bundle_22859cf8.es`);
    assert.match(b, /def arm_sensor01\(\):\n    o_m1_sensor_cage_a\.create\(\).*\n    o_m1_sensor_cage_b\.create\(\)/);
    assert.match(b, /pf_sensor01\.scan_standing\(0\.3, 18\)/);
    assert.match(b, /pf_sensor02\.scan_standing\(0\.3, 11\)/);
  });
});

// The position orders of the objects whose row names match, over a replay: [seconds, name, position], one per order (a repeat of
// the same position is a new revision of the row).
async function orders(world, name, seconds) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const names = new Map(bundles.bundles.flatMap(({ bundle, rows }) => rows.map((r) => [`${bundle >>> 0}:${r.typeIndex}`, r.name])));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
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
  const last = new Map();
  const out = [];
  for (let tick = 1; tick <= seconds * session.tickHz; tick++) {
    for (const m of session.handle({ now: tick, type: "tick" })) {
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        const n = c.kind === "object" && c.state?.device && names.get(`${c.item.bundle >>> 0}:${c.item.typeIndex}`);
        if (!n || !name.test(n)) continue;
        const p = Math.round(c.state.device.position * 1000) / 1000;
        const order = `${p} ${c.state.device.revision}`;
        if (last.get(n) !== order) out.push([tick / session.tickHz, n, p]);
        last.set(n, order);
      }
    }
  }
  return out;
}

const skip = bundlesPathFor(W, process.env) ? false : "no content export (set D1_BUNDLES_DIR)";

describe("The consoles' position orders over a replay", { skip }, () => {
  it("The Archive's vault core is ordered to 0.5 at the arm and at the use, and to 1 only after the defence", async () => {
    const got = await orders("act_venus_m05_vault", /pf_ia_vault_(core|terminal)\._object$/, 600);
    const of = (which) => got.filter(([, n]) => n.includes(which));
    const [core, terminal] = [of("core"), of("terminal")];
    assert.deepEqual(core.map((o) => o[2]).filter((p) => p), [0.5, 0.5, 1]);
    // The assist uses the core 20 s after it is armed; the defence's waves take far longer than that.
    assert.ok(core.at(-1)[0] - core.find((o) => o[2] === 0.5)[0] > 60, JSON.stringify(core));
    assert.deepEqual(terminal.map((o) => o[2]).filter((p) => p), [0.5, 0.5, 1]);
    assert.ok(Math.abs(terminal.at(-1)[0] - terminal.at(-2)[0] - 3) < 1, JSON.stringify(terminal)); // the 3 s scan
  });
  it("A Stranger's Call's first sensor goes to 0.3 at the use and to 1 about 18 s later", async () => {
    const got = await orders(W, /pf_sensor01\._object$/, 400);
    const part = got.find((o) => o[2] === 0.3);
    const done = got.find((o) => o[2] === 1);
    assert.ok(part && done && Math.abs(done[0] - part[0] - 18) < 1, JSON.stringify(got));
  });
});
