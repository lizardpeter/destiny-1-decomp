// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Which player it was (src/players.mjs): a made-up mission in which two players each take something and put it down in
// a place that is open to its bearer alone. Offline: no emulator, no client. The names are the test's own.

import assert from "node:assert/strict";
import { after, before, describe, it } from "node:test";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession } from "../src/session.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";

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
    path: "es/testland/test_bearers/test_bearers.es",
    text: `@activity_bundle("test_bearers")
@activity("test_bearers")
@start_slice("test_hall", "test_phase")
@phase("test_phase", "test_hall")
test_bearers_mission1 test_phase

@startup()
script ss_test_bearers():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
`,
  },
  {
    path: "es/testland/test_bearers/test_bearers_mission1.esp",
    text: `static_array<object, 2> load
static_array<object, 2> place
static_array<object_filter, 2> bearers
static_array<activity_flag, 2> bearer
static_array<interactable, 2> _use
incident_listener il_taken
incident_listener feed
object o_both
int put_down = 0

script init():
    pass

script complete():
    pass

script main():
    bearer[0].import_only_bind("test_bearer_a")
    bearer[1].import_only_bind("test_bearer_b")
    il_taken.listen_for("ammo_empty")
    feed.announce("kill")
    for i in range(0, 2):
        bearers[i].add_players_with_activity_flag(bearer[i])
        _use[i].import_only_bind(place[i])
        _use[i].set_enabled_player_filter(bearers[i])
        load[i].create()
        place[i].create()
    while put_down < 2:
        sleep(0.1)
        for i in range(0, 2):
            if load[i].holder() != "" and not bearer[i].has_player(load[i].holder()):
                bearer[i].add_player(load[i].holder())
            if place[i].next_user() != "":
                put_down = put_down + 1
                bearer[i].remove_players()
                load[i].delete_object()
    sleep_until(il_taken.next_player() == "bbbb", 0.1)
    o_both.create()
    sleep_until(false, 1)
`,
  },
];

// Whoever stepped on the plate has it, until he is down; then it goes to one who is on his feet.
const PLATE = FILES.map((f) => ({ path: f.path.replaceAll("test_bearers", "test_plate"), text: f.text.replaceAll("test_bearers", "test_plate") }));
PLATE[PLATE.length - 1].text = `player_trigger pt_plate
player_monitor pm_plate
object_filter of_his
object o_down

script init():
    pass

script complete():
    pass

script main():
    pt_plate.reset()
    sleep_until(pt_plate.is_triggered(), 0.1)
    his = pt_plate.tripped_by()
    of_his.clear()
    of_his.add_player(his)
    sleep_until(pm_plate.is_down(his), 0.1)
    o_down.create()
    of_his.clear()
    of_his.add_player(pm_plate.standing_player(7))
    sleep_until(false, 1)
`;

async function world(files = FILES, activity = "test_bearers") {
  const bs = await loadBullshcript();
  const scripts = new ScriptSet(bs.api, files);
  const make = (bundles) => ActivitySession.create({ activity, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
  // the content has no rows for the scripts' own handles: an interactable is a part of its object
  const session = await make((await make()).bundles.map((b) => ({ ...b, rows: b.rows.filter((r) => !/_use\[/.test(r.name)) })));
  const said = [];
  const send = (m) => { const out = session.handle(m); said.push(...out); return out; };
  let now = 0;
  const run = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) send({ now: (now += 1), type: "tick" }); };
  const rows = Object.fromEntries(session.bundles.flatMap((b) => b.rows.map((r) => [r.name.replace(/^test_phase\./, ""), { bundle: b.bundle, type_index: r.typeIndex }])));
  assert.deepEqual([...scripts.errorsByPath], []);
  send({ type: "start" });
  send({ players: [{ key: "aaaa", ready: true, slot: 0 }, { key: "bbbb", ready: true, slot: 1 }], type: "players" });
  send({ key: "aaaa", type: "player_spawned" });
  run(3);
  return { bs, flags: () => said.filter((m) => m.type === "activity_flag").map((m) => [m.hash, m.active, m.player]), run, row: (n) => rows[n], said, send, session };
}

describe("which player it was", { skip }, () => {
  // the activities whose rows the sidecar reads (D1_AH_SCRIPTS_ROWS_ACTIVITIES)
  const rows = process.env.D1_AH_SCRIPTS_SQUAD_GENERATION;
  before(() => { process.env.D1_AH_SCRIPTS_SQUAD_GENERATION = "1"; });
  after(() => { if (rows === undefined) delete process.env.D1_AH_SCRIPTS_SQUAD_GENERATION; else process.env.D1_AH_SCRIPTS_SQUAD_GENERATION = rows; });

  it("a flag on one player, an unnamed object he alone can use, and a report about him", async () => {
    const w = await world();
    const [a, b] = ["test_bearer_a", "test_bearer_b"].map((n) => w.bs.api.fnv1(n) >>> 0);
    assert.deepEqual(w.said.filter((m) => m.type === "announce").map((m) => m.name_hash), [w.bs.api.fnv1("kill") >>> 0]);
    w.send({ ...w.row("load[0]"), held: true, key: "bbbb", type: "object_held" });
    w.send({ ...w.row("load[1]"), held: true, key: "aaaa", type: "object_held" });
    w.run(0.5);
    assert.deepEqual(w.flags(), [[a, true, "bbbb"], [b, true, "aaaa"]]);
    // nobody the scripts opened anything to, then the two bearers: an unnamed object is the one that is open to him
    w.send({ at: [1, 2, 3], key: "cccc", names: [], type: "interaction" });
    w.run(0.5);
    assert.equal(w.flags().length, 2, "not his");
    w.send({ at: [1, 2, 3], key: "aaaa", names: [], type: "interaction" });
    w.run(0.5);
    assert.deepEqual(w.flags().slice(2), [[b, false, "aaaa"]]);
    w.send({ at: [1, 2, 3], key: "bbbb", names: [], type: "interaction" });
    w.run(0.5);
    assert.deepEqual(w.flags().slice(3), [[a, false, "bbbb"]]);
    // the report about the other player is read and passed over
    const both = () => w.said.some((m) => m.type === "rows" && m.changes.some((c) => c.kind === "object" && c.item.typeIndex === w.row("o_both").type_index && c.state.present));
    w.send({ key: "aaaa", name_hash: w.bs.api.fnv1("ammo_empty") >>> 0, type: "incident" });
    w.run(0.5);
    assert.equal(both(), false);
    w.send({ key: "bbbb", name_hash: w.bs.api.fnv1("ammo_empty") >>> 0, type: "incident" });
    w.run(0.5);
    assert.equal(both(), true);
  });

  it("who stepped on a plate, who of them is down, and somebody who is not", async () => {
    const w = await world(PLATE, "test_plate");
    const his = () => w.said.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.kind === "objectFilter" && c.item.typeIndex === w.row("of_his").type_index).at(-1).state.predicates.map((p) => p.item?.player);
    w.send({ ...w.row("pt_plate"), key: "bbbb", type: "trigger" });
    w.run(0.5);
    assert.deepEqual(his(), ["bbbb"]);
    w.send({ key: "aaaa", type: "player_died" });
    w.send({ key: "aaaa", type: "player_respawned" });
    w.run(0.5);
    assert.deepEqual(his(), ["bbbb"], "somebody else was down");
    w.send({ key: "bbbb", type: "player_died" });
    w.run(0.5);
    assert.deepEqual(his(), ["aaaa"], "whichever number is drawn, it is one who stands");
  });

  it("a wipe takes the flags of single players with it", async () => {
    const w = await world();
    w.send({ ...w.row("load[0]"), held: true, key: "bbbb", type: "object_held" });
    w.run(0.5);
    w.send({ type: "hard_wipe" });
    const [first, last] = w.flags();
    assert.deepEqual([first[1], last[1], last[2]], [true, false, "bbbb"]);
  });

  it("whoever a revive names is not dead any more, with three players too", async () => {
    const w = await world();
    w.send({ players: ["aaaa", "bbbb", "cccc"].map((key, slot) => ({ key, ready: true, slot })), type: "players" });
    const revived = w.bs.api.fnv1("player_resurrected") >>> 0;
    const dead = () => w.said.filter((m) => m.type === "all_dead").length;
    for (const key of ["aaaa", "bbbb", "cccc"]) {
      w.send({ key, type: "player_died" });
      w.run(0.5);
      w.send({ key, name_hash: revived, type: "incident" });
      w.run(0.5);
    }
    assert.equal(dead(), 0, "one after the other, each helped up again");
    for (const key of ["aaaa", "bbbb", "cccc"]) w.send({ key, type: "player_died" });
    w.run(0.5);
    assert.equal(dead(), 1);
  });

  it("an object without a name is nobody's where the rows are not read", async () => {
    delete process.env.D1_AH_SCRIPTS_SQUAD_GENERATION;
    try {
      const w = await world();
      w.send({ ...w.row("load[1]"), held: true, key: "aaaa", type: "object_held" });
      w.run(0.5);
      const flags = w.flags().length;
      w.send({ at: [1, 2, 3], key: "aaaa", names: [], type: "interaction" });
      w.run(0.5);
      assert.equal(w.flags().length, flags);
    } finally {
      process.env.D1_AH_SCRIPTS_SQUAD_GENERATION = "1";
    }
  });
});
