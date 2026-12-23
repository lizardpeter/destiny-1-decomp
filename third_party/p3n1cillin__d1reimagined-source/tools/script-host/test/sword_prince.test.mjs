// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Sword of Crota (act_moon_m4_uppercitadel, activity 178): the henge kill places the Hellmouth bundle's two henge waves and
// finishes only once the second wave's major knight, taken as the first Blade Prince (ours: the export names no prince), has been
// reported alive and has fallen. Text tests need nothing private; the replay needs the content export (D1_BUNDLES_DIR) and skips
// without it. Offline: nothing here says a squad spawns in game.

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
const W = "act_moon_m4_uppercitadel";
const read = (f) => readFileSync(join(SCRIPTS, W, "es", W, W, f), "utf8");
const PRINCE = "pf_encounter_simple_henge_wave1_b._squad[1]";

describe("The Sword of Crota henge kill script text", () => {
  it("places the henge waves and waits on them, with no 10 s stand-in", () => {
    const t = read(`${W}_mission2.esp`);
    assert.match(t, /enc_hellmouth_amb1\.begin_henge\(\)\s+sleep_until\(enc_hellmouth_amb1\.henge_cleared\(\)\)/);
    assert.ok(!/sleep\(10\)/.test(t));
  });
  it("never carries on the prince's wave", () => {
    assert.match(readFileSync(join(SCRIPTS, W, "es", W, `${W}_henge_b.esu`), "utf8"),/\.gone\(_squad\[1\], "enc_hellmouth_amb1\.henge_b\._squad\[1\]", true,/);
  });
});

const bundlesPath = bundlesPathFor(W, process.env);
const skip = bundlesPath ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

// Starts in phase_m4_hellmouth (the lab assist releases the volumes, not the squads) and reports each placed squad as the client
// does: alive 3 s after its placement, then 0 14 s later, except the prince: princeMode "unseen" (never reported), "alive" (never
// 0) or "falls" (as the rest). Returns the phases seen and whether the prince was placed.
async function play(princeMode, seconds) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPath);
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
  const session = await ActivitySession.create({
    activity: W, assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 5 }, bs, bundles, emit: () => undefined,
    incidents: IncidentTable.load(), phaseIndex: 1, scripts: synth.scripts,
  });
  const princeRow = bundles.bundles.flatMap((b) => b.rows.map((r) => ({ b: b.bundle, r }))).find((x) => x.r.name === PRINCE && x.b === 0xbb01bfea);
  const prince = `${princeRow.b}:${princeRow.r.typeIndex}`;
  const phases = [], pending = new Map();
  let princePlaced = false, t = 0;
  const send = (m) => {
    for (const o of session.handle(m)) {
      if (o.type === "phase") phases.push(o.name);
      if (o.type !== "rows") continue;
      for (const c of o.changes) {
        if (c.kind !== "squad" || c.state?.placedAt === undefined || !(c.state.bodies > 0)) continue;
        const k = `${c.item.bundle}:${c.item.typeIndex}`;
        if (k === prince) princePlaced = true;
        if (!pending.has(k) || pending.get(k).placedAt !== c.state.placedAt) pending.set(k, { bundle: c.item.bundle, type_index: c.item.typeIndex, n: c.state.bodies, placedAt: c.state.placedAt, at: t, stage: 0 });
      }
    }
  };
  send({ type: "start" });
  send({ key: "0", type: "player_spawned" });
  for (let i = 1; i <= seconds * session.tickHz; i++) {
    t = i / session.tickHz;
    send({ now: i, type: "tick" });
    for (const [k, p] of pending) {
      const mine = k === prince;
      if (p.stage === 0 && t - p.at > 3 && !(mine && princeMode === "unseen")) { p.stage = 1; send({ type: "squad_alive", bundle: p.bundle, count: p.n, type_index: p.type_index }); }
      else if (p.stage === 1 && t - p.at > 14 && !(mine && princeMode === "alive")) { p.stage = 2; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); }
    }
  }
  return { phases, princePlaced };
}

describe("The Sword of Crota henge kill, played with only the messages the activity host sends", { skip }, () => {
  it("does not finish while the prince has not been reported, however long the other squads have been down", async () => {
    const r = await play("unseen", 400);
    assert.ok(r.princePlaced, "the prince's squad is placed");
    assert.deepEqual(r.phases, ["phase_m4_hellmouth"]);
  });
  it("does not finish while the prince is alive", async () => {
    const r = await play("alive", 400);
    assert.ok(r.princePlaced);
    assert.deepEqual(r.phases, ["phase_m4_hellmouth"]);
  });
  it("finishes once the prince has fallen", async () => {
    const r = await play("falls", 400);
    assert.ok(r.princePlaced);
    assert.equal(r.phases[1], "phase_m4_uppercitadel_goto");
  });
});
