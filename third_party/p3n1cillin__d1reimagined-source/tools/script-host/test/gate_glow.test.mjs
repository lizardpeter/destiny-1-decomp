// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every Vex warp gate of every world is given its channel once its member row has gone out (src/gate_glow.mjs). The replays need the
// content export (D1_BUNDLES_DIR) and skip without it. Offline: nothing here says anything is seen in game.

import assert from "node:assert/strict";
import { existsSync, readdirSync } from "node:fs";
import { describe, it } from "node:test";
import { join } from "node:path";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { GateGlow, glowOf } from "../src/gate_glow.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { NamedMembers } from "../src/named_members.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { overlaySet } from "../tools/replay-generated.mjs";

const SCRIPTS = fileURLToPath(new URL("../../../ps4/scripts/56578", import.meta.url));
const TYPES = { Squad: 1, Actor: 2 };
const value = (w) => Math.round(w.state.behaviour.channels[0].values[0] * 100) / 100;

const BUNDLE = 0x0b2207ec;
const ROWS = [{ name: "g._squad", typeId: 1, typeIndex: 26, cells: [1] }, { name: "g._squad__gate", typeId: 2, typeIndex: 27, importIdent: 1121922920 }];
const squad = (state) => ({ kind: "squad", item: { bundle: BUNDLE, typeId: 1, typeIndex: 26 }, state });

// Runs `body` with named squads on and `generations` as a sidecar has it: GENERATION (an activity named for the row knobs),
// LEAVES (any other, as A Rising Tide) or none.
const withKnobs = async (generations, body) => {
  const knobs = ["D1_AH_SCRIPTS_SQUAD_GENERATION", "D1_AH_SCRIPTS_SQUAD_LEAVES", "D1_AH_SCRIPTS_NAMED_SQUADS"];
  const was = knobs.map((k) => process.env[k]);
  for (const k of knobs) delete process.env[k];
  process.env.D1_AH_SCRIPTS_NAMED_SQUADS = "1";
  if (generations) process.env[`D1_AH_SCRIPTS_SQUAD_${generations}`] = "1";
  try {
    await body();
  } finally {
    knobs.forEach((k, i) => { if (was[i] === undefined) delete process.env[k]; else process.env[k] = was[i]; });
  }
};

// One step as session.mjs collect() runs it: named members first, then the glow sees what goes out.
const rig = () => {
  const bundles = [{ bundle: BUNDLE, rows: ROWS }];
  const named = new NamedMembers(bundles, TYPES);
  const glow = new GateGlow(bundles, TYPES);
  let member; // the gate's row as last sent by the named members
  const step = (now, ...changes) => {
    named.apply(changes, now);
    for (const c of changes) if (c.kind === "actor") member = c.state;
    glow.saw(changes, now);
    const lit = glow.due(now);
    for (const w of lit) assert.equal(w.state.incarnation ?? 1, member.incarnation ?? 1, "on the member's own incarnation: no new gate");
    return lit.map((w) => [value(w), w.state.incarnation ?? 1, w.state.behaviour.incarnation]);
  };
  return { named, glow, step };
};

it("follows the member's row: placed once, a ramp two seconds apart, and again after remove(), kill() and a wipe", () => withKnobs("GENERATION", () => {
  const { named, glow, step } = rig();
  assert.deepEqual(step(10, squad({ bodies: 1, placedAt: 1 })), [[0.1, 1, 1]]);
  assert.deepEqual(step(11, squad({ bodies: 1, placedAt: 1 })), [], "an order is no new placement");
  assert.deepEqual(step(12), [[0.2, 1, 2]]);
  assert.deepEqual(step(20, squad({ bodies: 0, placedAt: null })), [], "removed");
  assert.deepEqual(step(21, squad({ bodies: 1, placedAt: 2 })), [[0.1, 2, 3]]);
  assert.deepEqual(step(22, squad({ bodies: 1, placedAt: 2, killed: 1 })), [], "killed: what was still to come");
  assert.deepEqual(step(30, squad({ bodies: 1, placedAt: 3, killed: 1 })), [[0.1, 3, 4]]);
  named.wiped();
  glow.clear();
  step(40, squad({ bodies: 0, placedAt: null }));
  assert.deepEqual(step(41, squad({ bodies: 1, placedAt: 4 })).map((w) => w[1]), [4]);
  assert.deepEqual(step(43).map((w) => w.slice(0, 2)), [[0.2, 4]]);
}));

const dir = process.env.D1_BUNDLES_DIR;

describe("every world's gates", { skip: dir ? false : "D1_BUNDLES_DIR is not set (the content export)" }, () => {
  it("each gate row has its squad and a channel, but for the three the recordings leave without", () => {
    let gates = 0;
    const without = [];
    // every world of the export, scripted or not
    for (const world of readdirSync(dir).filter((f) => /^[a-z0-9_]+\.json$/.test(f)).map((f) => f.slice(0, -5)).filter((w) => existsSync(bundlesPathFor(w, process.env) ?? ""))) {
      const { bundles = [] } = readBundlesFile(bundlesPathFor(world, process.env));
      const named = new NamedMembers(bundles, { Squad: 1, Actor: 2 });
      for (const { bundle, rows } of bundles) {
        for (const row of rows.filter((r) => r.typeId === 2 && r.importIdent === 1121922920)) {
          gates++;
          // its squad is named members only, so placing the squad sends the member's row, which the glow follows
          const squad = named.squads.get(named.squadOf.get(`${bundle >>> 0}:${row.typeIndex}`));
          assert.ok(squad && squad.cells > 0 && squad.members.length >= squad.cells, `${world} ${row.name}: its squad does not send it`);
          if (!glowOf(bundle, row.typeIndex).length) without.push(`${world} ${row.name}`);
        }
      }
    }
    assert.ok(gates >= 49, `${gates} gates`);
    assert.deepEqual(without.sort(), [
      "strike_tracker vex_mega_warpgate.sq_vex_warpgate_large__gate",
      "venus_raid_1 future_warpgate__gate",
      "venus_raid_1 past_warpgate__gate",
    ]);
  });

  const replay = async () => {
    const bs = await loadBullshcript();
    const W = "act_mars_m06_subway";
    const bundles = readBundlesFile(bundlesPathFor(W, process.env));
    const top = join(SCRIPTS, W);
    const session = await ActivitySession.create({ activity: W, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 6, scripts: overlaySet(bs.api, top, top) });
    const names = new Map(bundles.bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeId}:${r.typeIndex}`, r.name])));
    const sent = [];
    const take = (messages) => sent.push(...messages.filter((m) => m.type === "rows").flatMap((m) => m.changes).filter((c) => c.kind === "actor")
      .map((c) => ({ name: names.get(`${c.item.bundle >>> 0}:${c.item.typeId}:${c.item.typeIndex}`), state: c.state, value: c.state.behaviour?.channels.length ? value(c) : undefined }))
      .filter((c) => /warp_gate\d\._squad__gate$/.test(c.name)));
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    const run = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) take(session.handle({ now: session.ticks + 1, type: "tick" })); };
    run(2);
    for (const name of ["pt_warpgate1", "pt_warpgate2", "pt_warpgate3and4and5resident", "pt_warpgate3and4and5"]) {
      const [bundle, row] = bundles.bundles.flatMap((b) => b.rows.filter((r) => r.name === name).map((r) => [b.bundle, r]))[0];
      take(session.handle({ type: "trigger", bundle, type_index: row.typeIndex }));
    }
    run(5);
    return sent;
  };

  it("A Rising Tide's five gates are sent 0.2 after their member rows", () => withKnobs("LEAVES", async () => {
    const lit = (await replay()).filter((c) => c.value !== undefined);
    assert.deepEqual(lit.map((c) => `${c.name} ${c.value}`).sort(), [1, 2, 3, 4, 5].map((n) => `pf_warp_gate${n}._squad__gate 0.2`));
  }));

  it("with the generations off the gates' member rows are what the named members send, and no more", () => withKnobs(undefined, async () => {
    const sent = await replay();
    assert.ok(sent.length > 0);
    assert.deepEqual(sent.filter((c) => c.state.behaviour), []);
  }));
});
