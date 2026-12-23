// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// kills_from_alive for squad rows that SHARE an import identifier: the kill goes to the row whose live count dropped (creditRowKill),
// not through reportSquadKill(ident), which cannot name a row without a position. The class tests need nothing; the BullShcript-shape
// tests need a built BullShcript checkout; the replay needs D1_BUNDLES_DIR (the content export) too and skips, saying so, without it.
// Offline: synthetic reports, no emulator, no client. Nothing here says a kill is credited in game.

import assert from "node:assert/strict";
import { resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { KILLS_GATE, KillsFromAlive, creditRowKill, minimalKillDetails } from "../src/kills_from_alive.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { SYNTHETIC_FILES } from "./synthetic.mjs";

const SHARED = 0xd04758e3; // an identifier two rows carry in these tests (made up here, any value does)
const UNIQUE = 0x27c686d5;
const RIVER = { "1:20": SHARED, "1:25": SHARED, "1:30": UNIQUE };
const COUNTS = { [SHARED]: 2, [UNIQUE]: 1 };

function make(gate) {
  const calls = [];
  const logs = [];
  const k = new KillsFromAlive({
    creditRow: (key, ident) => calls.push(["row", key, ident]),
    gate,
    identOf: (key) => RIVER[key],
    kill: () => calls.push(["kill"]),
    log: (t) => logs.push(t),
    sharedBy: (ident) => COUNTS[ident] ?? 0,
    squadKill: (ident) => calls.push(["squad_kill", ident]),
  });
  return { calls, k, logs };
}

describe("a drop on a row whose identifier other rows share", () => {
  it("credits that row only (ungated), logging the drop", () => {
    const { calls, k, logs } = make();
    k.onAlive("1:20", 3);
    k.onAlive("1:25", 3);
    assert.equal(k.onAlive("1:25", 2), 1);
    assert.deepEqual(calls, [["row", "1:25", SHARED], ["kill"]]);
    assert.deepEqual(logs, ["kills-from-alive: 1:25 -1 (3 -> 2) credited to the row (ident 0xd04758e3 shared by 2 rows)"]);
  });

  it("credits each lost member of a several-member drop to the row", () => {
    const { calls, k } = make();
    k.onAlive("1:20", 4);
    assert.equal(k.onAlive("1:20", 1), 3);
    assert.deepEqual(calls.filter((c) => c[0] === "row").map((c) => c[1]), ["1:20", "1:20", "1:20"]);
    assert.equal(calls.filter((c) => c[0] === "squad_kill").length, 0);
  });

  it("gated: credits the row after the kill incident before the drop, and says 'a -> b'", () => {
    const { calls, k, logs } = make(KILLS_GATE);
    k.onAlive("1:25", 2, 0);
    k.onKillIncident(10);
    assert.equal(k.onAlive("1:25", 1, 10.2), 1);
    assert.deepEqual(calls, [["row", "1:25", SHARED], ["kill"]]);
    assert.match(logs[0], /^kills-from-alive: 1:25 -1 \(2 -> 1\) credited to the row \(ident 0xd04758e3 shared by 2 rows\)$/);
  });

  it("gated: credits the row for the kill incident that follows the drop", () => {
    const { calls, k, logs } = make(KILLS_GATE);
    k.onAlive("1:20", 2, 0);
    assert.equal(k.onAlive("1:20", 1, 10), 0);
    assert.equal(k.onKillIncident(10.4), 1);
    assert.deepEqual(calls, [["row", "1:20", SHARED], ["kill"]]);
    assert.match(logs[0], /\(2 -> 1\) credited to the row/);
  });

  it("gated: a drop no kill incident goes with credits nothing", () => {
    const { calls, k } = make(KILLS_GATE);
    k.onAlive("1:25", 2, 0);
    k.onAlive("1:25", 0, 50);
    assert.equal(k.onKillIncident(60), 0);
    assert.deepEqual(calls, []);
  });

  it("a row the script removed is not credited", () => {
    const { calls, k } = make();
    k.onAlive("1:25", 2);
    k.onChange({ item: { bundle: 1, typeIndex: 25 }, kind: "squad", state: { killed: 1 } }, undefined);
    assert.equal(k.onAlive("1:25", 0), 0);
    assert.deepEqual(calls, []);
  });
});

describe("unique-ident and no-ident rows are as before", () => {
  it("a unique identifier still goes through squadKill(ident) + kill, with the old log line", () => {
    const { calls, k, logs } = make();
    k.onAlive("1:30", 2);
    k.onAlive("1:30", 1);
    assert.deepEqual(calls, [["squad_kill", UNIQUE], ["kill"]]);
    assert.deepEqual(logs, ["kills-from-alive: 1:30 -1 (2 -> 1) credited as squad_kill 0x27c686d5 + kill"]);
  });

  it("gated, a unique identifier keeps the old log line", () => {
    const { calls, k, logs } = make(KILLS_GATE);
    k.onAlive("1:30", 2, 0);
    k.onKillIncident(5);
    k.onAlive("1:30", 1, 5.1);
    assert.deepEqual(calls, [["squad_kill", UNIQUE], ["kill"]]);
    assert.deepEqual(logs, ["kills-from-alive: 1:30 -1 credited (kill incident before the drop)"]);
  });

  it("a row with no identifier is only a kill, with the old log line", () => {
    const { calls, k, logs } = make();
    k.onAlive("1:99", 2);
    k.onAlive("1:99", 1);
    assert.deepEqual(calls, [["kill"]]);
    assert.deepEqual(logs, ["kills-from-alive: 1:99 -1 (2 -> 1) credited as kill (the squad row has no import identifier)"]);
  });

  it("without sharedBy/creditRow (every earlier caller) a shared identifier is reported by squadKill as before", () => {
    const calls = [];
    const k = new KillsFromAlive({ identOf: (key) => RIVER[key], kill: () => calls.push(["kill"]), squadKill: (i) => calls.push(["squad_kill", i]) });
    k.onAlive("1:25", 2);
    k.onAlive("1:25", 1);
    assert.deepEqual(calls, [["squad_kill", SHARED], ["kill"]]);
    assert.deepEqual(calls.at(-1), ["kill"]);
    assert.deepEqual(minimalKillDetails(), { assists: [], killer: {}, victim: {} });
  });
});

describe("creditRowKill", () => {
  const fakeRuntime = () => {
    const records = new Map();
    return { world: { identKills: new Map(), record: (k) => records.get(k) ?? records.set(k, {}).get(k) }, records };
  };
  it("adds one to the row's creditedKills (BullShcript's hex item key) and to the identifier's count", () => {
    const rt = fakeRuntime();
    creditRowKill(rt, "255:7", SHARED);
    creditRowKill(rt, "255:7", SHARED);
    creditRowKill(rt, "255:8", SHARED);
    assert.equal(rt.records.get("ff:7").creditedKills, 2);
    assert.equal(rt.records.get("ff:8").creditedKills, 1);
    assert.equal(rt.world.identKills.get(SHARED), 3);
  });
  it("throws when BullShcript's world state has another shape", () => {
    assert.throws(() => creditRowKill({}, "1:2", 3), /BullShcript changed/);
    assert.throws(() => creditRowKill({ world: { identKills: {}, record: () => ({}) } }, "1:2", 3), /BullShcript changed/);
    assert.throws(() => creditRowKill({ world: { identKills: new Map(), record: () => undefined } }, "1:2", 3), /BullShcript changed/);
  });
});

const skipBs = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR or D1_TIGER_DIR)";
if (skipBs) console.log(`# kills_from_alive_shared BullShcript tests skipped: ${skipBs}`);

describe("the BullShcript shape creditRowKill relies on", { skip: skipBs }, () => {
  it("the runtime has world.record(), world.identKills (a Map), identSquads(); a row credit is what creditSharedKill writes", async () => {
    const bs = await loadBullshcript();
    const s = await ActivitySession.create({
      activity: "test_cine",
      bs,
      emit: () => undefined,
      incidents: new IncidentTable(),
      killsFromAlive: true,
      scripts: new ScriptSet(bs.api, SYNTHETIC_FILES),
    });
    const rt = s.runtime;
    assert.equal(typeof rt.identSquads, "function");
    assert.equal(typeof rt.world.record, "function");
    assert.ok(rt.world.identKills instanceof Map);
    // upstream's own credit (creditSharedKill) and ours write the same field
    assert.equal(typeof rt.creditSharedKill, "function", "BullShcript's creditSharedKill is still the shared-ident route (see creditRowKill)");
    creditRowKill(rt, "255:7", SHARED);
    assert.equal(rt.world.at("ff:7").creditedKills, 1);
    assert.equal(rt.world.identKills.get(SHARED), 1);
    // the identifiers are the host's own; a session with this knob asks it how many rows share one
    assert.equal(s.kills.sharedBy(SHARED), 0);
  });
});

// The World's Grave (act_moon_m3_lowercitadel), the Strength fight: sc_kill waits on squads_dead([sq_m3_guard_front, sq_m3_guard_rear]) and the two of them
// sq_m3_guard_front and sq_m3_guard_rear, carry one import identifier. The reports below are synthetic: every placed squad's count
// is sent, then each member of each squad dies as a kill incident (1825) followed by the count dropping by one.
const WORLD = "act_moon_m3_lowercitadel";
const FOLDER = resolve(fileURLToPath(new URL("../../../ps4/scripts/56578", import.meta.url)), WORLD);
const bundlesFile = bundlesPathFor(WORLD);
const skipReplay = skipBs || (!bundlesFile ? `D1_BUNDLES_DIR is not set to the content export folder holding ${WORLD}.json` : false);
if (skipReplay) console.log(`# kills_from_alive_shared replay skipped: ${skipReplay}`);

async function replay({ rowCredit }) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesFile);
  const scripts = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles).scripts;
  const s = await ActivitySession.create({
    activity: WORLD,
    // the assist releases the player-only waits (the area is reached); not the squad ones
    assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 20 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    killsFromAlive: true,
    killsGate: true,
    phaseIndex: 2, // phase_strength
    scripts,
  });
  if (!rowCredit) s.kills.creditRow = undefined; // the path of main: reportSquadKill(ident) only
  const messages = [];
  const placed = new Map();
  let tick = 0;
  const take = (out) => {
    messages.push(...out);
    for (const m of out) {
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind === "squad" && c.state?.bodies > 0) placed.set(`${c.item.bundle}:${c.item.typeIndex}`, { item: c.item, n: c.state.bodies });
      }
    }
  };
  const step = () => take(s.handle({ now: (tick += 1), type: "tick" }));
  take(s.handle({ type: "start" }));
  take(s.handle({ key: "0", type: "player_spawned" }));
  // the goto is released by the lab assist at 20 s and the fight is placed just after; the kill gate's own assist (a player reaching
  // pt_obj) comes 20 s later, so the kills below are credited before it (the settle stays short)
  for (let i = 0; i < 25 * s.tickHz; i += 1) step();
  const alive = (p, n) => take(s.handle({ bundle: p.item.bundle, count: n, type: "squad_alive", type_index: p.item.typeIndex }));
  for (const p of placed.values()) alive(p, p.n);
  // the shared wait samples the counts once a second: the client reports a squad standing for a moment before its members fall
  for (let i = 0; i < 3 * s.tickHz; i += 1) step();
  for (const p of placed.values()) {
    for (let n = p.n; n > 0; n -= 1) {
      take(s.handle({ id: 1825, type: "incident" }));
      step();
      alive(p, n - 1);
      step();
    }
  }
  for (let i = 0; i < 30 * s.tickHz; i += 1) step();
  return {
    logs: messages.filter((m) => m.type === "log").map((m) => m.text),
    phases: messages.filter((m) => m.type === "phase").map((m) => m.name),
    placed,
  };
}

describe("a shared-ident wait on the content export (The World's Grave, Strength)", { skip: skipReplay }, () => {
  it("with the row credit the kill step ends and the next phase starts; without it the squads' own reports end the wait", async () => {
    const fixed = await replay({ rowCredit: true });
    assert.ok(fixed.placed.size >= 2, `the fight placed its guard squads (${fixed.placed.size})`);
    assert.deepEqual(fixed.phases.slice(0, 2), ["phase_strength", "phase_strength_b"], "kill_cleared() came true: phase_strength ended");
    assert.ok(!fixed.logs.some((t) => /ASSIST.*kill_gate_open/.test(t)), "the kill ended on the deaths, not on the objective trigger's assist");
    const lines = fixed.logs.filter((t) => /credited to the row \(ident 0x[0-9a-f]+ shared by \d+ rows\)/.test(t));
    assert.ok(lines.length >= 2, "kills were credited to rows of a shared identifier");

    const old = await replay({ rowCredit: false });
    // The row credit no longer decides whether the kill STEP ends. Why: the step waits on squads through the shared squad wait (carry.mjs), whose
    // `gone()` is true for a squad the client reported alive once its REPORTED count (`count_at_firing_area()`, which kill credit does not touch)
    // has held at 0 for 3 s (`held_down(3)`). `alive_count()`, the placed roster that the credit lowers, is only the other branch of the same
    // `or`. This replay's client reports every squad down to 0, so with or without the credit the step ends on those counts, not on the
    // objective trigger's assist. What the credit still decides, and what this test pins, is the credited lines (kills reaching the rows of the
    // shared identifier: >= 2 with it, none without it).
    assert.ok(!old.logs.some((t) => /ASSIST.*kill_gate_open/.test(t)), "the kill step ends on the client's own counts, not on the assist");
    assert.deepEqual(old.phases.slice(0, 2), ["phase_strength", "phase_strength_b"], "the kill step ended without the row credit (the reported counts)");
    assert.equal(old.logs.filter((t) => /credited to the row/.test(t)).length, 0);
  });
});
