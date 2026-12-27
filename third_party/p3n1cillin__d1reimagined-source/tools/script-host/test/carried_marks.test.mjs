// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every world that drops squads, and the Vault of Glass's sister raid on the moon (moon_raid_1: respawns and orders in one step), played by the offline synthetic client (tools/mission-player.mjs). Whatever a carrier or a squad's members drop goes out
// with the carried mark (3, or 2 once let go) on its first bodies, also where an order to the squad went out ahead of them; and what
// nothing drops has the mark it would have without that case. Needs BullShcript and the private content export (D1_BUNDLES_DIR) and
// skips without them (the made-up mission needs BullShcript only). The client is not the game and does not reach every drop
// (NOT_REACHED). D1_TEST_WIPE=1 plays the wipe replay too (several minutes more). Nothing here says a mission works in game.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { after, describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { Carriers } from "../src/carriers.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { drive } from "../tools/mission-player.mjs";
import { worldsIn } from "../tools/replay-generated.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
// The synthetic client gets to no drop in these: their waits want more of a game than it is.
const NOT_REACHED = ["act_moon_m1_launchtubes", "raid_epiphany"];
const drops = (world) => readdirSync(join(SCRIPTS, world), { recursive: true })
  .some((f) => /\.es[a-z]?$/.test(f) && readFileSync(join(SCRIPTS, world, f), "utf8").includes(".drop_squad("));
// What our servers set for every activity, and what only the raids get besides (D1_AH_SCRIPTS_ROWS_ACTIVITIES).
const KNOBS = ["CARRIERS", "NAMED_SQUADS", "SQUAD_LEAVES", "MEMBER_STATES", "ABILITIES"].map((k) => `D1_AH_SCRIPTS_${k}`);
const RAID_KNOBS = ["SQUAD_GENERATION", "HOP_ONS", "OBJECT_STATES"].map((k) => `D1_AH_SCRIPTS_${k}`);
const PROFILES = process.env.D1_TEST_WIPE === "1" ? ["fast", "wipe"] : ["fast"];
const skipFor = (world) => !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)"
  : !existsSync(bundlesPathFor(world, process.env) ?? "") ? `D1_BUNDLES_DIR is not set to the content export folder holding ${world}.json` : false;

// One replay. `bare`: dropped squads whose first bodies came unmarked. `others`: the marks of every squad and member nothing dropped.
// `early`: whether an order ever went out ahead of a carrier's bodies.
async function replay(bs, world, bundles, scripts, profile, off) {
  const unfilled = Carriers.prototype.unfilled;
  let early = false;
  Carriers.prototype.unfilled = function (held, state) {
    const is = !off && unfilled.call(this, held, state);
    early ||= is;
    return is;
  };
  try {
    const session = await ActivitySession.create({ activity: world, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0, scripts });
    const names = new Map(bundles.bundles.flatMap((b) => b.rows.filter((r) => r.typeId === 1).map((r) => [`${b.bundle >>> 0}:${r.typeIndex}`, r.name])));
    const key = (item) => `${item.bundle >>> 0}:${item.typeIndex}`;
    const asked = new Set();
    const dropped = new Set();
    const waiting = new Set();
    const bare = new Set();
    const marks = [];
    let came = 0;
    const handle = session.handle.bind(session);
    session.handle = (msg) => {
      const out = handle(msg);
      for (const { changes } of out.filter((m) => m.type === "rows")) {
        // (a carrier's drop is on its row, a squad's members' on the squad's)
        for (const { item, kind, state } of changes) {
          if (!state.drop) continue;
          const drop = `${kind}/${key(item)}/${state.incarnation ?? 1}/${state.drop.id}`;
          if (asked.has(drop)) continue;
          asked.add(drop);
          for (const squad of state.drop.squads) {
            waiting.add(key(squad));
            dropped.add(key(squad));
          }
        }
        for (const { item, kind, state } of changes) {
          if (kind !== "squad" && kind !== "actor") continue;
          const squad = kind === "squad" ? key(item) : session.namedMembers.squadOf.get(key(item));
          marks.push({ squad, row: `${kind} ${key(item)} ${names.get(squad)}`, mode: state.spawnMode });
          const stands = state.bodies > 0 || state.named || state.roster?.some((n) => n > 0);
          if (kind !== "squad" || !stands || !waiting.delete(squad)) continue;
          came++;
          if (state.spawnMode === undefined) bare.add(names.get(squad));
        }
      }
      return out;
    };
    drive(session, profile, 1500, bundles);
    const others = marks.filter((m) => !dropped.has(m.squad)).map((m) => `${m.row} ${m.mode}`);
    return { bare: [...bare], came, early, others };
  } finally {
    Carriers.prototype.unfilled = unfilled;
  }
}

// A made-up mission: `main` is what a test of it does.
const mission = (main) => [
  { path: "bs/activities/common/story_common.bs", text: `@activity_bundle("story_common")
class c_encounter__story_common : c_encounter:
    lifetime lifetime
    timer lifetime_timer
` },
  { path: "es/testland/test_marks/test_marks.es", text: `@activity_bundle("test_marks")
@activity("test_marks")
@start_slice("test_hall", "test_phase")
@phase("test_phase", "test_hall")
test_marks_mission1 test_phase

@startup()
script ss_test_marks():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
` },
  { path: "es/testland/test_marks/test_marks_mission1.esp", text: `@member_counts({0x00000001: 1})
squad sq_ship
squad_member sq_ship__pilot
@member_counts({0x00000002: 3})
squad sq_crew

script init():
    pass

script complete():
    pass

script main():
${main}` },
];
const REMOVED = `    sq_ship.place()
    sleep(1)
    sq_crew.set_task("0x6F994D3E")
    sq_ship__pilot.drop_squad(sq_crew)
    sq_crew.remove()
`;
const TWICE = `    sq_ship.place()
    sleep(1)
    sq_ship__pilot.drop_squad(sq_crew)
    sleep(20)
    sq_ship__pilot.drop_squad(sq_crew)
`;

// The made-up mission's session, and everything it says while `seconds` go by; `answer(second, say)` talks back.
async function play(main, seconds, answer = () => undefined) {
  const bs = await loadBullshcript();
  const scripts = new ScriptSet(bs.api, mission(main));
  const make = (bundles) => ActivitySession.create({ activity: "test_marks", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
  const session = await make((await make()).bundles);
  assert.deepEqual([...scripts.errorsByPath], []);
  const rows = session.bundles.flatMap((b) => b.rows.map((r) => ({ ...r, bundle: b.bundle })));
  const said = [];
  const say = (msg) => said.push(...session.handle(msg));
  say({ type: "start" });
  for (let now = 1; now <= seconds * session.tickHz; now++) {
    say({ now, type: "tick" });
    if (now % session.tickHz === 0) answer(now / session.tickHz, (msg, name) => {
      const row = rows.find((r) => r.name.endsWith(name));
      say({ bundle: row.bundle, type_index: row.typeIndex, ...msg });
    });
  }
  return { session, changes: said.filter((m) => m.type === "rows").flatMap((m) => m.changes) };
}

describe("what a carrier drops comes with its mark", () => {
  const all = [...KNOBS, ...RAID_KNOBS];
  const was = all.map((k) => process.env[k]);
  const set = (world) => {
    for (const k of KNOBS) process.env[k] = "1";
    for (const k of RAID_KNOBS) process.env[k] = /raid/.test(world) ? "1" : "";
  };
  set("");
  after(() => all.forEach((k, i) => (was[i] === undefined ? delete process.env[k] : (process.env[k] = was[i]))));

  const madeUp = { skip: findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" };
  it("a squad removed as it is dropped keeps no mark", madeUp, async () => {
    const { session, changes } = await play(REMOVED, 3);
    assert.ok(changes.some((c) => c.state.drop));
    assert.deepEqual([...session.carriers.modes], []);
  });

  // A mission has no squad generations, so no dropsRunOn(): a new wave would have the client put the squad's members away.
  it("a second drop on a squad with survivors stays in its wave", madeUp, async () => {
    for (const survivors of [undefined, 2]) {
      const { changes } = await play(TWICE, 30, (second, say) => {
        if (second === 10 && survivors !== undefined) say({ type: "squad_alive", count: survivors }, "sq_crew");
      });
      const waves = changes.filter((c) => c.kind === "squad" && c.state.spawnMode === 3).map((c) => c.state.wave);
      assert.ok(waves.length >= 2, "two drops");
      assert.equal(new Set(waves).size, 1, `survivors ${survivors}: waves ${waves}`);
    }
  });

  for (const world of worldsIn(SCRIPTS).filter((w) => drops(w) || w === "moon_raid_1")) {
    it(world, { skip: skipFor(world) }, async () => {
      set(world);
      const bs = await loadBullshcript();
      const bundles = readBundlesFile(bundlesPathFor(world, process.env));
      const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
      // (a public area has no mission phase, so no wipe to replay)
      for (const profile of world.startsWith("ambient_") ? ["fast"] : PROFILES) {
        const on = await replay(bs, world, bundles, scripts, profile, false);
        assert.deepEqual(on.bare, [], profile);
        // Where no order went out ahead, a replay without the case is this one over again.
        if (on.early) assert.deepEqual(on.others, (await replay(bs, world, bundles, scripts, profile, true)).others, profile);
        if (profile === "fast" && drops(world) && !NOT_REACHED.includes(world)) assert.ok(on.came > 0, "no drop reached");
      }
    });
  }
});
