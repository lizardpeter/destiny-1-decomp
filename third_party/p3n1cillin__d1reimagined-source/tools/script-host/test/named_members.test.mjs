// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A named member as a raid's boss needs it: the channels, flags and events of its unit, the second health of it, and its end
// (src/row_reports.mjs); who may be named to it, a filter that holds only within a volume and a zone's count; a squad that
// puts down one body of another; and a verb whose path has the hash of a row's name (src/verb_names.mjs). A made-up mission,
// offline: no emulator, no client. The names are the test's own, but for the two whose hashes are the same.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { after, describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { NamedMembers } from "../src/named_members.mjs";
import { bindSquadReports } from "../src/natives56578.mjs";
import { installLeaveVerbs } from "../src/row_reports.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const KNOBS = ["SQUAD_GENERATION", "HOP_ONS", "OBJECT_STATES", "CARRIERS", "INTERACTABLE", "NAMED_SQUADS", "MEMBER_STATES"].map((k) => `D1_AH_SCRIPTS_${k}`);

const FILES = [
  {
    path: "bs/activities/common/story_common.bs",
    text: `@activity_bundle("story_common")
class c_encounter__story_common : c_encounter:
    lifetime lifetime
    timer lifetime_timer
`,
  },
  {
    path: "es/testland/test_king/test_king.es",
    text: `@activity_bundle("test_king")
@activity("test_king")
@start_slice("test_hall", "test_phase")
@phase("test_phase", "test_hall")
test_king_mission1 test_phase

@startup()
script ss_test_king():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
`,
  },
  {
    path: "es/testland/test_king/test_king_mission1.esp",
    text: `squad sq_king
squad_member sq_king__king
@member_counts({0x00000001: 2})
squad sq_acolytes
@member_counts({0x00000002: 4})
squad sq_eyes
@member_counts([{0x00000003: 1}, {0x00000003: 1}, {0x00000003: 1}, {0x00000003: 1}])
static_array<squad, 4> sq_lurk
object_filter of_inside
trigger_volume tv_room
trigger_volume tv_hall
safe_zone om_hall
object o_told
object o_fights
object o_hurt
object o_all_in

script init():
    pass

script complete():
    pass

script main():
    of_inside.add_all_players()
    of_inside.keep_in(tv_room)
    sq_king__king.set_control_flag(16, true)
    sq_king__king.set_channel_scalar("0x8F5DEA89", 2)
    sq_king__king.listen_for_event("attack_complete")
    sq_king.place()
    sq_king__king.place()
    for i in range(0, 4):
        sq_lurk[i].activate_temperament("0x1EB290E3")
    sq_lurk[2].respawn()
    sq_acolytes.respawn()
    sleep_until(sq_king__king.event_has_come("attack_complete"), 0.1)
    o_told.create()
    sq_king__king.listen_for_event("attack_complete")
    sq_king__king.set_channel_scalar("0x8F5DEA89", 0)
    sleep_until(sq_king__king.get_shield_fraction() < 0.85, 0.1)
    o_hurt.create()
    sleep_until(sq_acolytes.is_fighting(), 0.1)
    o_fights.create()
    sq_acolytes.drop_squad(sq_eyes, 1)
    sleep_until(om_hall.count_inside() >= 2, 0.1)
    o_all_in.create()
    sq_king.kill()
`,
  },
];

describe("a named member, and what a raid's boss asks of it", { skip }, () => {
  const was = KNOBS.map((k) => process.env[k]);
  for (const k of KNOBS) process.env[k] = "1";
  after(() => KNOBS.forEach((k, i) => (was[i] === undefined ? delete process.env[k] : (process.env[k] = was[i]))));

  it("its channels, flags and events, its second health, and who stands where", async () => {
    const bs = await loadBullshcript();
    const scripts = new ScriptSet(bs.api, FILES);
    const make = (bundles) => ActivitySession.create({ activity: "test_king", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
    const session = await make((await make()).bundles); // (the stand-in bundles, taken for the content's: a named member is only looked for there)
    assert.deepEqual([...scripts.errorsByPath], []);
    const rows = Object.fromEntries(session.bundles.flatMap((b) => b.rows.map((r) => [r.name.replace(/^test_phase\./, ""), { bundle: b.bundle, type_index: r.typeIndex }])));
    const said = [];
    const send = (m) => said.push(...session.handle(m));
    let now = 0;
    const run = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) send({ now: (now += 1), type: "tick" }); };
    const changes = (name, kind) => said.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.kind === kind && c.item.typeIndex === rows[name].type_index && c.item.bundle === rows[name].bundle).map((c) => JSON.parse(JSON.stringify(c.state)));
    const last = (name, kind) => changes(name, kind).at(-1);
    const there = (name) => !!last(name, "object")?.present;
    send({ type: "start" });
    send({ players: [{ key: "aaaa", ready: true, slot: 0 }, { key: "bbbb", ready: true, slot: 1 }], type: "players" });
    send({ key: "aaaa", type: "player_spawned" });
    run(3);

    // What the unit is told: a channel known by its number only, the flag that is its own, and the event it is asked for.
    const king = last("sq_king__king", "actor"), fnv = (s) => bs.api.fnv1(s) >>> 0;
    assert.equal(king.placed, true);
    assert.deepEqual(king.behaviour.channels, [{ id: 0x8f5dea89, values: [2] }]);
    assert.deepEqual(king.events.map((e) => (e ? [e.name >>> 0, e.count] : e)).filter(Boolean), [[fnv("attack_complete"), 1]]);
    assert.deepEqual([king.behaviour.awarenessFlags & 16, king.behaviour.awarenessMask & 16], [16, 16]);

    // The filter's second predicate: only who stands in the volume, so whoever does not is taken out.
    const [all, room] = last("of_inside", "objectFilter").predicates;
    assert.deepEqual([all.kind, room.kind, room.remove, room.inside, room.item.typeIndex], ["allPlayers", "volume", true, false, rows.tv_room.type_index]);

    // "sq_lurk[2].activate_temperament" is a verb, although the hash of it is that of the row "lifetime": the thread went on.
    assert.equal(fnv("sq_lurk[2].activate_temperament"), fnv("lifetime"));
    assert.equal(last("sq_lurk[2]", "squad").bodies, 1);

    // The event as the client reports it: how often it has heard each of them, and which has come since it was asked for.
    assert.equal(there("o_told"), false);
    send({ ...rows.sq_king__king, counts: [1, 0, 0, 0], fired: 1, type: "actor_events" });
    run(0.5);
    assert.equal(there("o_told"), true);
    assert.deepEqual(last("sq_king__king", "actor").behaviour.channels, [{ id: 0x8f5dea89, values: [0] }]);
    assert.deepEqual(last("sq_king__king", "actor").events.map((e) => e?.count).filter(Boolean), [2]);

    // Its second health is whole until something else is reported.
    send({ ...rows.sq_king__king, fraction: 0.93, type: "actor_shield" });
    run(0.5);
    assert.equal(there("o_hurt"), false);
    send({ ...rows.sq_king__king, fraction: 0.8, type: "actor_shield" });
    run(0.5);
    assert.equal(there("o_hurt"), true);

    // A squad fights once its own state says so; then its members put down one of the four Eyes.
    send({ ...rows.sq_acolytes, state: 2, type: "squad_state" });
    run(0.5);
    assert.equal(there("o_fights"), false);
    send({ ...rows.sq_acolytes, state: 3, type: "squad_state" });
    run(0.5);
    assert.equal(there("o_fights"), true);
    assert.deepEqual([last("sq_eyes", "squad").bodies, last("sq_eyes", "squad").spawnMode], [1, 3]);

    // Two of them are in the hall, and he is told to die.
    send({ ...rows.om_hall, inside: 1, type: "safe_zone" });
    run(0.5);
    assert.equal(there("o_all_in"), false);
    send({ ...rows.om_hall, inside: 2, type: "safe_zone" });
    run(0.5);
    assert.equal(there("o_all_in"), true);
    assert.deepEqual([last("sq_king", "squad").killed, last("sq_king", "squad").bodies], [1, 0]);
  });
});

// Outside D1_AH_SCRIPTS_ROWS_ACTIVITIES the host blanks the row settings and says D1_AH_SCRIPTS_SQUAD_LEAVES.
const LEAVES = { D1_AH_SCRIPTS_SQUAD_GENERATION: "", D1_AH_SCRIPTS_HOP_ONS: "", D1_AH_SCRIPTS_OBJECT_STATES: "", D1_AH_SCRIPTS_CARRIERS: "",
  D1_AH_SCRIPTS_SQUAD_LEAVES: "1", D1_AH_SCRIPTS_NAMED_SQUADS: "1", D1_AH_SCRIPTS_MEMBER_STATES: "1" };
function leavesEnv() {
  const was = Object.keys(LEAVES).map((k) => [k, process.env[k]]);
  Object.assign(process.env, LEAVES);
  return () => was.forEach(([k, v]) => (v === undefined ? delete process.env[k] : (process.env[k] = v)));
}

it("where a squad only leaves, a member comes and goes with the scripts, not with the players' kills or a wave", () => {
  const restore = leavesEnv();
  try {
    const types = { Squad: 1, Actor: 2 };
    const named = new NamedMembers([{ bundle: 9, rows: [{ typeId: 1, typeIndex: 5, name: "sq_boss", cells: [1] }, { typeId: 2, typeIndex: 6, name: "sq_boss__boss" }] }], types);
    const item = { bundle: 9, typeId: 1, typeIndex: 5 };
    const actor = { bundle: 9, typeId: 2, typeIndex: 6 };
    const squad = (state) => {
      const changes = [{ item, kind: "squad", state }];
      named.apply(changes);
      return changes.filter((c) => c.kind === "actor").map((c) => [c.state.placed, c.state.incarnation]);
    };
    assert.deepEqual(squad({ bodies: 1, placedAt: 1 }), [[true, undefined]]);
    named.reportMember(actor, true);
    named.reportMember(actor, false); // the players
    assert.deepEqual(squad({ bodies: 1, placedAt: 2 }), [], "placed again: he stays dead");
    assert.deepEqual(squad({ bodies: 1, placedAt: 2, wave: 1 }), [], "a wave takes nobody away");
    assert.deepEqual(squad({ bodies: 0, placedAt: 2, wave: 1 }), [[false, undefined]], "removed");
    assert.deepEqual(squad({ bodies: 1, placedAt: 3, wave: 1 }), [[true, 2]], "and back");
  } finally {
    restore();
  }
});

it("where a squad only leaves, a killed squad of named members comes again with place()", { skip: skip || (!bundlesPathFor("quest_bonzo_dlc01", process.env) && "no content export (set D1_BUNDLES_DIR)") }, async () => {
  const restore = leavesEnv();
  try {
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(bundlesPathFor("quest_bonzo_dlc01", process.env));
    const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, "quest_bonzo_dlc01")), bundles);
    const session = await ActivitySession.create({ activity: "quest_bonzo_dlc01", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
    session.handle({ type: "start" });
    const named = session.namedMembers;
    const [key, sq] = [...named.squads].find(([, s]) => s.cells > 0 && s.members.length >= s.cells);
    const [bundle, typeIndex] = key.split(":").map(Number);
    let now = 0;
    const act = (verb) => {
      session.sandboxApi.runRowAction(session.runtime, bundle, session.types.Squad, typeIndex, verb, []);
      // (the clock runs on: a place() of the same tick keeps its placedAt)
      let out = [];
      for (let i = 0; i < 2 * session.tickHz; i++) out = out.concat(session.handle({ now: (now += 1), type: "tick" }));
      return out.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.item.bundle >>> 0 === bundle);
    };
    const member = (changes) => changes.filter((c) => c.kind === "actor" && c.item.typeIndex === sq.members[0]).at(-1)?.state;
    const first = member(act("place"));
    assert.equal(first?.placed, true);
    act("kill");
    const back = act("place");
    assert.equal(back.filter((c) => c.kind === "squad" && c.item.typeIndex === typeIndex).at(-1).state.named, true);
    assert.deepEqual([member(back)?.placed, member(back)?.incarnation > (first.incarnation ?? 1)], [true, true]);
  } finally {
    restore();
  }
});

it("what the scripts remove() or kill() reads as gone at once, though the client last said it stands", { skip: skip || (!bundlesPathFor("quest_bonzo_dlc01", process.env) && "no content export (set D1_BUNDLES_DIR)") }, async () => {
  const restore = leavesEnv();
  const counts = process.env.D1_AH_SCRIPTS_SQUAD_COUNTS;
  process.env.D1_AH_SCRIPTS_SQUAD_COUNTS = "1";
  try {
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(bundlesPathFor("quest_bonzo_dlc01", process.env));
    const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, "quest_bonzo_dlc01")), bundles);
    const session = await ActivitySession.create({ activity: "quest_bonzo_dlc01", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
    session.handle({ type: "start" });
    const [key, sq] = [...session.namedMembers.squads].find(([, s]) => s.cells > 0 && s.members.length >= s.cells);
    const [bundle, typeIndex] = key.split(":").map(Number);
    const { Squad, Actor } = session.types;
    let now = 0;
    const act = (typeId, index, verb) => {
      const said = session.sandboxApi.runRowAction(session.runtime, bundle, typeId, index, verb, []);
      for (let i = 0; i < 2 * session.tickHz; i++) session.handle({ now: (now += 1), type: "tick" });
      return String(said);
    };
    const member = sq.members[0];
    const up = () => {
      act(Squad, typeIndex, "place");
      act(Actor, member, "place"); // (one taken away by himself comes back by his own place())
      session.handle({ type: "actor_state", bundle, type_index: member, generation: session.namedMembers.members.get(`${bundle}:${member}`).n, cookie: 0, pc: 0, failed: false });
      session.handle({ type: "squad_alive", bundle, type_index: typeIndex, count: 1 });
      assert.notEqual(act(Squad, typeIndex, "alive_count"), "0");
    };
    for (const [typeId, index, verb] of [[Squad, typeIndex, "remove"], [Squad, typeIndex, "kill"], [Actor, member, "remove"], [Actor, member, "kill"]]) {
      up();
      act(typeId, index, verb);
      assert.equal(act(Squad, typeIndex, "alive_count"), "0", `${typeId}.${verb}() then the squad's count`);
      assert.equal(act(Actor, member, "is_alive"), "false", `${typeId}.${verb}() then the member`);
    }
    // The member's kill() not as the last step: the squad goes after it and is placed again.
    for (const verb of ["remove", "kill"]) {
      up();
      act(Actor, member, "kill");
      act(Squad, typeIndex, verb);
      act(Squad, typeIndex, "place");
      session.handle({ type: "actor_state", bundle, type_index: member, generation: session.namedMembers.members.get(`${bundle}:${member}`).n, cookie: 0, pc: 0, failed: false });
      session.handle({ type: "squad_alive", bundle, type_index: typeIndex, count: 1 });
      assert.notEqual(act(Squad, typeIndex, "alive_count"), "0", `member.kill(), squad.${verb}(), place()`);
      assert.notEqual(act(Actor, member, "is_alive"), "false", `member.kill(), squad.${verb}(), place()`);
    }
  } finally {
    restore();
    if (counts === undefined) delete process.env.D1_AH_SCRIPTS_SQUAD_COUNTS; else process.env.D1_AH_SCRIPTS_SQUAD_COUNTS = counts;
  }
});

it("after a squad left, an order to its member is no placement of him", () => {
  const restore = leavesEnv();
  try {
    let bodies = 0;
    const writer = { bodies: (_row, n) => { bodies = n; }, set: () => undefined };
    const runtime = { writer, now: 0, context: { state: { squad: () => ({ bodies }) } } };
    const named = { squads: new Map([["1:0", { cells: 1, members: [5] }]]), squadOf: new Map([["1:5", "1:0"]]), members: new Map(), memberAlive: new Map() };
    const state = { gone: new Set(), goneMembers: new Map(), named, down: new Map() };
    bindSquadReports(runtime, new Map(), (bundle, i) => `${bundle.toString(16)}:${i}`, undefined, state);
    const squad = { bundle: 1, typeId: 1, typeIndex: 0 };
    const order = (more = {}) => writer.set({ bundle: 1, typeId: 2, typeIndex: 5 }, { kind: "actor", state: { placed: true, ...more } });
    const read = () => [state.gone.has("1:0"), (state.goneMembers.get("1:5")?.gone ?? false) !== false];
    writer.bodies(squad, 1);
    order();
    writer.bodies(squad, 0);
    order();
    assert.deepEqual(read(), [true, true], "squad gone, then an order");
    writer.bodies(squad, 1);
    assert.deepEqual(read(), [false, false], "placed again");
    order({ kill: { epoch: 1 } });
    order();
    order({ kill: { epoch: 1 } });
    assert.deepEqual(read(), [false, true], "his own kill(), then orders");
    writer.bodies(squad, 0);
    writer.bodies(squad, 1);
    order({ kill: { epoch: 1 } });
    assert.deepEqual(read(), [false, false], "the old kill is not a new one");
  } finally {
    restore();
  }
});

it("a squad group's kill() empties each of its squads", () => {
  const restore = leavesEnv();
  try {
    const verbs = [];
    const emptied = [];
    const bs = { nativeRegistry: { rowVerb: (applies, handler) => verbs.push({ applies, handler }), lookup: () => () => true } };
    installLeaveVerbs(bs);
    const types = { Squad: 1, SquadGroup: 14 };
    const writer = { bodies: (row) => emptied.push(row.typeIndex) };
    const squad = (typeIndex) => ({ row: { typeId: 1, typeIndex }, types, writer, children: [] });
    const group = { row: { typeId: 14, typeIndex: 9 }, types, writer, children: [squad(1), { types, writer, children: [squad(2)] }] };
    assert.ok(verbs[0].applies(group));
    assert.equal(verbs[0].handler(group, "kill"), true);
    assert.deepEqual(emptied, [1, 2]);
  } finally {
    restore();
  }
});

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// The squads a world's scripts kill() or remove(), by the names in the script (a loop's `sq` by the list it walks).
function leavingSquads(world) {
  const out = new Map(); // name -> verb
  for (const f of readdirSync(join(SCRIPTS, world), { recursive: true })) {
    if (!/\.es[pu]?$/.test(String(f))) continue;
    let list = [];
    for (const line of readFileSync(join(SCRIPTS, world, String(f)), "utf8").split(/\r?\n/)) {
      list = /^\s*for sq in \[(.*)\]:/.exec(line)?.[1].split(",").map((s) => s.trim()) ?? list;
      const call = /\b(\w*(?:sq|squad)\w*(?:\[\d+\])?)\.(kill|remove)\(\)/.exec(line);
      // (a `__` name is a squad's named member, not a squad)
      if (!call || call[1].includes("__")) continue;
      for (const name of call[1] === "sq" ? list : [call[1]]) out.set(name, call[2]);
    }
  }
  return out;
}

const worlds = readdirSync(SCRIPTS, { withFileTypes: true }).filter((d) => d.isDirectory())
  .map((d) => [d.name, leavingSquads(d.name)]).filter(([, squads]) => squads.size);
const walkSkip = skip || (!bundlesPathFor("quest_bonzo_dlc01", process.env) && "no content export (set D1_BUNDLES_DIR)");

describe("every world whose scripts kill() or remove() a squad says so without the row settings", { skip: walkSkip }, () => {
  it("in each of them", async (t) => {
    const restore = leavesEnv();
    try {
      const bs = await loadBullshcript();
      const problems = [];
      for (const [world, squads] of worlds) {
        const file = bundlesPathFor(world, process.env);
        if (!file || !existsSync(file)) { problems.push(`${world}: no content export`); continue; }
        const bundles = readBundlesFile(file);
        const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
        const session = await ActivitySession.create({ activity: world, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
        session.handle({ type: "start" });
        let now = 0;
        const act = (row, verb) => {
          session.sandboxApi.runRowAction(session.runtime, row.bundle, row.typeId, row.typeIndex, verb, []);
          return session.handle({ now: (now += 1), type: "tick" }).flatMap((m) => (m.type === "rows" ? m.changes : []))
            .filter((c) => c.item.bundle === row.bundle && c.item.typeIndex === row.typeIndex && c.kind === "squad").at(-1)?.state;
        };
        let walked = 0;
        for (const b of bundles.bundles) {
          for (const r of b.rows) {
            const verb = r.typeId === session.types.Squad ? squads.get(r.name?.replace(/^.*\./, "")) : undefined;
            if (!verb) continue;
            const row = { bundle: b.bundle, typeId: r.typeId, typeIndex: r.typeIndex };
            const placed = act(row, "place");
            const gone = act(row, verb);
            walked += 1;
            if (verb === "kill") {
              // Emptied, so the next place() and a respawn() say something.
              for (const again of ["place", "respawn"]) {
                // (a respawn() tops up what the client says is gone: its count of 0)
                if (again === "respawn") session.handle({ type: "squad_alive", bundle: row.bundle, type_index: row.typeIndex, count: 0 });
                const back = act(row, again);
                if (!(back?.bodies > 0 || back?.named)) problems.push(`${world}: ${r.name} kill() then ${again}() -> ${JSON.stringify(back)}`);
                act(row, "kill");
              }
              if (gone?.bodies > 0) problems.push(`${world}: ${r.name}.kill() keeps ${gone.bodies} bodies`);
            }
            // A squad of named members only sends no bodies either way: it says that they stand (named) until they do not.
            const ok = verb === "kill" ? (gone?.killed ?? 0) > (placed?.killed ?? 0) : !!gone && !gone.named && !(gone.bodies > 0);
            if (!ok) problems.push(`${world}: ${r.name}.${verb}() -> ${JSON.stringify(gone)}`);
          }
        }
        if (!walked) problems.push(`${world}: none of ${[...squads.keys()]} in its content`);
        t.diagnostic(`${world}: ${walked}`);
      }
      assert.ok(worlds.length > 5, `the walk finds the worlds (${worlds.length})`);
      assert.deepEqual(problems, []);
    } finally {
      restore();
    }
  });
});
