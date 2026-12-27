// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Warmind (act_cosmo_m2_dome_c) and Chamber of Night (act_moon_m5_strength): each step that waits for the player, replayed with only
// the messages the activity host sends. Doing the action advances at once; not doing it does not advance within 170 s. Needs the private
// content export (D1_BUNDLES_DIR) and skips without it. Offline: nothing here says how it plays in game.

import assert from "node:assert/strict";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const WARMIND = "act_cosmo_m2_dome_c";
const NIGHT = "act_moon_m5_strength";
const skip = bundlesPathFor(WARMIND, process.env) && bundlesPathFor(NIGHT, process.env) ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

// A mission from one of its phases, with the client's messages sent by the test.
async function open(world, phaseIndex) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({ activity: world, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex, scripts: synth.scripts });
  const row = (name) => {
    for (const b of bundles.bundles) for (const r of b.rows) if (r.name === name) return { bundle: b.bundle, type_index: r.typeIndex, ident: r.importIdent, key: `${b.bundle >>> 0}:${r.typeIndex}` };
    throw new Error(`no row ${name}`);
  };
  const g = { t: 0, phases: [], positions: new Map(), pending: [], logs: [] };
  const take = (messages) => {
    for (const m of messages) {
      if (m.type === "phase") g.phases.push([g.t, m.name]);
      if (m.type === "activity_complete") g.done = g.t;
      for (const c of m.type === "rows" ? m.changes : []) {
        const k = `${c.item.bundle >>> 0}:${c.item.typeIndex}`;
        if (c.kind === "object" && c.state?.device) g.positions.set(k, c.state.device.position);
        if (c.kind === "squad" && c.state?.placedAt !== undefined && c.state.bodies > 0) g.pending.push({ k, bundle: c.item.bundle, type_index: c.item.typeIndex, count: c.state.bodies });
      }
    }
  };
  let tick = 0;
  g.send = (m) => take(session.handle(m));
  g.run = (seconds) => {
    for (let i = 0; i < seconds * session.tickHz; i++) {
      tick += 1;
      g.t = tick / session.tickHz;
      g.send({ now: tick, type: "tick" });
    }
  };
  // seconds until `done()` holds, stepping one at a time; Infinity past `limit`
  g.until = (done, limit) => {
    const from = g.t;
    while (!done()) {
      if (g.t - from >= limit) return Infinity;
      g.run(1);
    }
    return g.t - from;
  };
  g.row = row;
  g.use = (name) => g.send({ type: "interaction", names: [row(name).ident] });
  g.trigger = (name) => g.send({ type: "trigger", ...row(name) });
  g.alive = (name, count) => g.send({ type: "squad_alive", ...row(name), count });
  g.position = (name) => g.positions.get(row(name).key);
  g.phase = () => g.phases.at(-1)?.[1];
  g.send({ type: "start" });
  g.send({ key: "0", type: "player_spawned" });
  return g;
}

const dry = "cosmo_m2_phase01_dry_sea";

describe("The Warmind, on the client's reports", { skip }, () => {
  const amplifier = (i) => `obj_m2_o2b_placement._objects[${i}]`;
  const atAmplifiers = async () => {
    const g = await open(WARMIND, 1);
    g.run(5);
    g.trigger(`${dry}.obj_m2_o2a._player_trigger`);
    g.run(25);
    return g;
  };

  for (const order of [[0, 1], [1, 0]]) {
    it(`both amplifiers scan in the order ${order.join(", ")} and the step ends at once, each cage opening after its scan`, async () => {
      const g = await atAmplifiers();
      for (const i of order) {
        g.use(amplifier(i));
        g.run(2);
        assert.ok(Math.abs(g.position(amplifier(i)) - 0.1) < 1e-6);
        g.run(9);
        assert.equal(g.position(amplifier(i)), 1);
        assert.equal(g.position(`o_m02_antenna${i + 1}_cage`), 1);
      }
      assert.ok(g.until(() => g.phase() !== dry, 30) < 8, `still in ${g.phase()}`);
    });
  }

  it("does not end the amplifier step within 170 s of nothing, nor of one amplifier alone", async () => {
    const none = await atAmplifiers();
    none.run(140); // 170 s from the objective
    assert.equal(none.phase(), dry);
    const one = await atAmplifiers();
    one.use(amplifier(1));
    one.run(170);
    assert.equal(one.phase(), dry);
  });

  it("ends on the Fallen tap's destruction, the mission following at once, and not within 170 s without it", async () => {
    const g = await open(WARMIND, 4);
    g.run(20);
    assert.equal(g.done, undefined);
    g.send({ type: "incident", name: "destructible_kill", key: "0" });
    assert.ok(g.until(() => g.done !== undefined, 30) < 6);
    const idle = await open(WARMIND, 4);
    idle.run(170);
    assert.equal(idle.done, undefined);
  });
});

const hell = "phase_2_hellmouth";

describe("Chamber of Night, on the client's reports", { skip }, () => {
  const crack = (i) => `obj_m5_multi_placement._objects[${i}]`;

  it("ends the Hellmouth step on the two scans, in either order, shortly after the Ghost's lines", async () => {
    for (const order of [[0, 1], [1, 0]]) {
      const g = await open(NIGHT, 0);
      g.run(30);
      g.use(crack(order[0]));
      g.run(5);
      assert.equal(g.position(crack(order[0])), 1);
      g.use(crack(order[1]));
      const took = g.until(() => g.phase() !== hell, 60);
      assert.ok(took < 25, `${took} s after the second scan`);
      assert.equal(g.position(crack(0)), 0);
      assert.equal(g.position(crack(1)), 0);
    }
  });

  it("does not end the Hellmouth step within 170 s of no scan, nor of one scan", async () => {
    const none = await open(NIGHT, 0);
    none.run(170);
    assert.equal(none.phase(), hell);
    const one = await open(NIGHT, 0);
    one.run(30);
    one.use(crack(0));
    one.run(170);
    assert.equal(one.phase(), hell);
  });

  const cave = ["sq_cave_ledge", "sq_cave_floor"];
  const atCave = async () => {
    const g = await open(NIGHT, 5);
    g.run(20);
    for (const sq of cave) g.alive(sq, 3);
    g.trigger("pt_gate_rush"); // a player coming near opens nothing
    g.run(5);
    return g;
  };
  // the chamber bundle's rush gate (the approach's bundle has a gate of the same name)
  const gate = (g) => g.positions.get(`${0xd53aaa20 >>> 0}:${g.row("o_gate_swords").type_index + 2}`);

  it("opens the rush gate once the cave's two squads are dead, not on approach and not on one of them", async () => {
    const g = await atCave();
    g.run(100);
    assert.notEqual(gate(g), 1);
    g.alive(cave[0], 0);
    g.run(10);
    assert.notEqual(gate(g), 1);
    g.alive(cave[1], 0);
    assert.ok(g.until(() => gate(g) === 1, 30) <= 5);
  });
});
