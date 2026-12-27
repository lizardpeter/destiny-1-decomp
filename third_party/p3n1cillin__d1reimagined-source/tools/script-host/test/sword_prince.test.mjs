// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Sword of Crota (act_moon_m4_uppercitadel, activity 178): the henge kill places the Hellmouth bundle's two henge waves and
// finishes only once the second wave's major knight, taken as the first Blade Prince (ours: the export names no prince), has been
// reported alive and has fallen. Text tests need nothing private; the replay needs the content export (D1_BUNDLES_DIR) and skips
// without it. Also the Upper Citadel: its squads are placed with the trigger objective, before the volume is reached, and a party that
// triggers everything at once and never goes back still ends the mission. Offline: nothing here says a squad spawns in game.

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
const AHEAD = ["sq_overlook_support1", "sq_overlook_support3", "sq_chainroom_melee1", "sq_chainroom_melee2", "sq_chainroom_support1", "sq_chainroom_support2", "sq_chainroom_support3", "sq_chainroom_support4", "sq_overlook_anchor1"];

describe("The Sword of Crota henge kill script text", () => {
  it("places the henge waves and waits on them, with no 10 s stand-in", () => {
    const t = read(`${W}_mission2.esp`);
    assert.match(t, /enc_hellmouth_amb1\.begin_henge\(\)\s+(?:#.*\s+)?sleep_until\(enc_hellmouth_amb1\.henge_cleared\(\) or enc_uppercitadel_m4\.passed\(\)\)/);
    assert.ok(!/sleep\(10\)/.test(t));
  });
  it("never carries on the prince's wave", () => {
    assert.match(readFileSync(join(SCRIPTS, W, "es", W, `${W}_henge_b.esu`), "utf8"),/\.gone\(_squad\[1\], "enc_hellmouth_amb1\.henge_b\._squad\[1\]", true,/);
  });
});

const bundlesPath = bundlesPathFor(W, process.env);
const skip = bundlesPath ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

// Starts in the given phase (phase_m4_hellmouth unless said; the lab assist releases the volumes, not the squads) and reports each placed squad as the client
// does: alive 3 s after its placement, then 0 14 s later, except the prince: princeMode "unseen" (never reported), "alive" (never
// 0) or "falls" (as the rest). Returns the phases seen, whether the prince was placed and, by UC
// squad name, the script seconds of each of its placements and, by phase name, when the phase began. seenFrom(name): the earliest
// second a UC squad is reported alive (Infinity: never).
async function play(princeMode, seconds, phaseIndex = 1, assist = ["trigger", "interactable", "cinematic", "ready"], delay = 5, seenFrom = () => 0) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPath);
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
  const session = await ActivitySession.create({
    activity: W, assist: { kinds: new Set(assist), seconds: delay }, bs, bundles, emit: () => undefined,
    incidents: IncidentTable.load(), phaseIndex, scripts: synth.scripts,
  });
  const princeRow = bundles.bundles.flatMap((b) => b.rows.map((r) => ({ b: b.bundle, r }))).find((x) => x.r.name === PRINCE && x.b === 0xbb01bfea);
  const prince = `${princeRow.b}:${princeRow.r.typeIndex}`;
  const uc = new Map(bundles.bundles.find((b) => b.bundle === 0x502ef696).rows.map((r) => [`${0x502ef696}:${r.typeIndex}`, r.name]));
  const phases = [], began = new Map(), pending = new Map(), placements = new Map();
  let princePlaced = false, t = 0;
  const send = (m) => {
    for (const o of session.handle(m)) {
      if (o.type === "phase") { phases.push(o.name); began.set(o.name, t); }
      if (o.type !== "rows") continue;
      for (const c of o.changes) {
        if (c.kind !== "squad" || c.state?.placedAt === undefined || !(c.state.bodies > 0)) continue;
        const k = `${c.item.bundle}:${c.item.typeIndex}`;
        if (k === prince) princePlaced = true;
        const name = uc.get(k);
        if (name?.startsWith("sq_") && pending.get(k)?.placedAt !== c.state.placedAt) placements.set(name, [...(placements.get(name) ?? []), t]);
        if (!pending.has(k) || pending.get(k).placedAt !== c.state.placedAt) pending.set(k, { name, bundle: c.item.bundle, type_index: c.item.typeIndex, n: c.state.bodies, placedAt: c.state.placedAt, at: t, stage: 0 });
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
      if (p.stage === 0 && t - p.at > 3 && t >= seenFrom(p.name ?? "") && !(mine && princeMode === "unseen")) { p.stage = 1; p.seen = t; send({ type: "squad_alive", bundle: p.bundle, count: p.n, type_index: p.type_index }); }
      else if (p.stage === 1 && t - p.seen > 11 && !(mine && princeMode === "alive")) { p.stage = 2; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); }
    }
  }
  return { phases, began, princePlaced, placements };
}

describe("The Sword of Crota Upper Citadel, the party ahead of the fight", { skip }, () => {
  it("places the squads before the trigger is reached, and the anchor of the chain room without the pool approach", async () => {
    const r = await play("falls", 200, 3, ["interactable", "cinematic", "ready"]);
    assert.deepEqual(r.phases, ["phase_m4_uppercitadel"], "no volume is reached, so the phase holds at its trigger");
    for (const n of AHEAD) assert.equal(r.placements.get(n)?.length, 1, `${n} placed once`);
    const last = Math.max(...AHEAD.slice(0, 8).map((n) => r.placements.get(n)[0]));
    assert.ok(Math.abs(r.placements.get("sq_overlook_anchor1")[0] - last - 5) < 1, "the overlook's anchor 5 s after the others");
    assert.ok(r.placements.get("sq_chainroom_anchor1")?.[0] > r.placements.get("sq_overlook_anchor1")[0] + 14, "after the others fell");
    assert.ok(!r.placements.has("sq_overlook_support4"));
  });
  it("ends the mission when everything is triggered at once, placing nobody twice", async () => {
    const r = await play("falls", 900, 3, undefined, 1);
    assert.deepEqual(r.phases, ["phase_m4_uppercitadel", "phase_m4_uppercitadel_darkness", "phase_m4_uppercitadel_close"]);
    for (const n of [...AHEAD, "sq_chainroom_anchor1", "sq_chainroom_wave3_major1"]) assert.equal(r.placements.get(n)?.length, 1, `${n} placed once`);
    assert.ok([...r.placements.values()].every((l) => l.length === 1), "no squad placed twice");
  });
  const room = (n) => /^sq_chainroom_(anchor|melee|support)/.test(n);
  it("leaves the chain room to be fought by a party that stays at the overlook", async () => {
    // the volumes are reached after 100 s; the client first reports the chain room's squads at 140 s
    const r = await play("falls", 900, 3, undefined, 100, (n) => (room(n) ? 140 : 0));
    assert.ok(r.began.get("phase_m4_uppercitadel_darkness") > 151, `clear waited for the chain room (${r.began.get("phase_m4_uppercitadel_darkness")})`);
    assert.equal(r.phases.at(-1), "phase_m4_uppercitadel_close");
  });
  it("does not hang on chain room squads that are never reported", async () => {
    const r = await play("falls", 900, 3, undefined, 1, (n) => (room(n) ? Infinity : 0));
    assert.equal(r.phases.at(-1), "phase_m4_uppercitadel_close");
  });
});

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
