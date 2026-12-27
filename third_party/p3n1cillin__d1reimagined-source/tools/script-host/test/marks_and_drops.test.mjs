// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Whom a filter names besides everybody (one player, who carries a status, who is not in a volume), an effect for whoever
// stands somewhere, the marker over a relic, and a squad whose members put another one down (src/row_reports.mjs,
// players.mjs, carriers.mjs): a made-up mission. Offline: no emulator, no client. The names are the test's own.

import assert from "node:assert/strict";
import { after, describe, it } from "node:test";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession } from "../src/session.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const KNOBS = ["SQUAD_GENERATION", "HOP_ONS", "OBJECT_STATES", "CARRIERS", "INTERACTABLE", "NAMED_SQUADS"].map((k) => `D1_AH_SCRIPTS_${k}`);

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
    path: "es/testland/test_marks/test_marks.es",
    text: `@activity_bundle("test_marks")
@activity("test_marks")
@start_slice("test_hall", "test_phase")
@phase("test_phase", "test_hall")
test_marks_mission1 test_phase

@startup()
script ss_test_marks():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
`,
  },
  {
    path: "es/testland/test_marks/test_marks_mission1.esp",
    text: `object o_relic
object_filter of_bearer
object_filter of_open
hop_on ho_bearer
hop_on ho_blast
trigger_volume tv_cover
incident_listener feed
@member_counts({0x00000001: 2})
squad sq_acolytes
@member_counts({0x00000002: 4})
squad sq_eyes
squad sq_guards
objective_timer _clock bind(o_relic)
object o_again
object o_sack
objective_timer _swell bind(o_sack)

script init():
    pass

script complete():
    pass

script main():
    o_relic.make_carryable()
    o_relic.hide_marker(11)
    o_relic.create()
    o_sack.create()
    _swell.activate(2)
    _swell.start()
    sleep(0.1)
    _clock.activate(50)
    _clock.stop()
    ho_bearer.set_filter(of_bearer)
    of_open.add_all_players()
    of_open.leave_out(tv_cover)
    of_open.leave_out_status("0x91365CEA")
    c_lifetime_script_utilities.get_lifetime_sensor().set_quarantine(64, tv_cover, "way_in")
    ho_blast.set_volume(tv_cover)
    sq_acolytes.respawn()
    sleep_until(o_relic.holder() != "", 0.1)
    of_bearer.clear()
    of_bearer.add_player(o_relic.holder())
    o_relic.show_marker(11)
    feed.announce("kill", o_relic.holder())
    sq_acolytes.drop_squad(sq_eyes)
    _clock.start()
    _clock.add_time(30)
    for i in range(0, 3):
        sq_guards.reinforce(1)
        sleep(0.5)
    _clock.cut_to(5)
    c_lifetime_script_utilities.get_lifetime_sensor().clear_quarantine()
    sleep_until(o_again.is_alive(), 0.1)
`,
  },
];

describe("filters, markers and squads that put down squads", { skip }, () => {
  const was = KNOBS.map((k) => process.env[k]);
  for (const k of KNOBS) process.env[k] = "1";
  after(() => KNOBS.forEach((k, i) => (was[i] === undefined ? delete process.env[k] : (process.env[k] = was[i]))));

  it("the bearer's own effect and marker, who is left out of a blast, and the Eyes the Acolytes put down", async () => {
    const bs = await loadBullshcript();
    const scripts = new ScriptSet(bs.api, FILES);
    const make = (bundles) => ActivitySession.create({ activity: "test_marks", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
    // The stand-in bundles, taken for the content's: there a timer over an object is a part of it and no row.
    const session = await make((await make()).bundles.map((b) => ({ ...b, rows: b.rows.filter((r) => !/_(clock|swell)$/.test(r.name)) })));
    assert.deepEqual([...scripts.errorsByPath], []);
    const rows = Object.fromEntries(session.bundles.flatMap((b) => b.rows.map((r) => [r.name.replace(/^test_phase\./, ""), { bundle: b.bundle, type_index: r.typeIndex }])));
    const said = [];
    const send = (m) => { const out = session.handle(m); said.push(...out); return out; };
    let now = 0;
    const run = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) send({ now: (now += 1), type: "tick" }); };
    const last = (name) => said.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.item.typeIndex === rows[name].type_index && c.item.bundle === rows[name].bundle && kinds[name] === c.kind).at(-1)?.state;
    const kinds = { ho_bearer: "hopOn", ho_blast: "hopOn", o_relic: "object", of_bearer: "objectFilter", of_open: "objectFilter", sq_acolytes: "squad", sq_eyes: "squad", sq_guards: "squad" };
    send({ type: "start" });
    send({ players: [{ key: "aaaa", ready: true, slot: 0 }, { key: "bbbb", ready: true, slot: 1 }], type: "players" });
    send({ key: "aaaa", type: "player_spawned" });
    run(3);

    const volume = { bundle: rows.tv_cover.bundle, typeIndex: rows.tv_cover.type_index };
    const plain = (state) => JSON.parse(JSON.stringify(state));
    const [all, cover, status] = plain(last("of_open").predicates);
    assert.equal(all.kind, "allPlayers");
    assert.deepEqual([cover.kind, cover.remove, cover.inside, cover.item.bundle, cover.item.typeIndex], ["volume", true, true, volume.bundle, volume.typeIndex]);
    assert.deepEqual([status.kind, status.remove, status.statusNameHash], ["status", true, 0x91365cea]);
    assert.equal(last("ho_blast").volume.typeIndex, volume.typeIndex);
    // The lifetime says where the party has to be, and where the client puts whoever is not there.
    const life = () => plain(said.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.kind === "lifetime").at(-1).state).quarantine;
    assert.deepEqual([life().sliceSet, life().volume.bundle, life().volume.typeIndex, life().name], [64, volume.bundle, volume.typeIndex, bs.api.fnv1("way_in") >>> 0]);
    // The sack's timer starts in the tick the sack is made: the object goes first, its timer the tick after, with the start it had.
    const sack = said.flatMap((m) => (m.type === "rows" ? m.changes : [])).filter((c) => c.kind === "object" && c.item.typeIndex === rows.o_sack.type_index).map((c) => plain(c.state));
    assert.equal(sack[0].objectTimer, undefined);
    assert.deepEqual([sack.at(-1).incarnation, sack.at(-1).objectTimer.total, sack.at(-1).objectTimer.running.seconds, sack.at(-1).objectTimer.running.rate], [sack[0].incarnation, 2, 2, 1]);
    assert.equal(sack.filter((x) => x.objectTimer).length, 1);
    assert.deepEqual(last("o_relic").commands, [{ carry: true }, { marker: { shown: false, which: 11 } }]);
    assert.deepEqual([last("sq_acolytes").bodies, last("sq_acolytes").drop, last("sq_eyes")?.bodies ?? 0], [2, undefined, 0]);
    // Its time stands at the whole, and is drawn.
    assert.deepEqual([last("o_relic").objectTimer.active, last("o_relic").objectTimer.running, last("o_relic").objectTimer.total], [true, undefined, 50]);

    send({ ...rows.o_relic, held: true, key: "bbbb", type: "object_held" });
    run(0.5);
    assert.deepEqual(plain(last("of_bearer").predicates), [{ item: { player: "bbbb" }, kind: "player" }]);
    assert.deepEqual(last("o_relic").commands.at(-1), { marker: { shown: true, which: 11 } });
    assert.deepEqual(said.filter((m) => m.type === "announce"), [{ name_hash: bs.api.fnv1("kill") >>> 0, player: "bbbb", type: "announce" }]);

    // More time, on what is left and on the whole; the guards come one by one.
    const { running, total } = last("o_relic").objectTimer;
    assert.deepEqual([Math.round(running.seconds), total], [80, 80]);
    assert.equal(last("sq_guards").bodies, 1);

    // The Acolytes' row names the drop, and the Eyes are theirs until the client says that it is done.
    const drop = last("sq_acolytes").drop;
    assert.deepEqual([drop.id, drop.squads.map((s) => s.typeIndex)], [1, [rows.sq_eyes.type_index]]);
    assert.deepEqual([last("sq_eyes").bodies, last("sq_eyes").spawnMode], [4, 3]);
    send({ ...rows.sq_acolytes, drop_id: 1, in_progress: true, type: "squad_drop_ack" });
    run(0.5);
    assert.equal(last("sq_eyes").spawnMode, 3);
    send({ ...rows.sq_acolytes, drop_id: 1, in_progress: false, type: "squad_drop_ack" });
    run(0.5);
    assert.deepEqual([last("sq_eyes").bodies, last("sq_eyes").spawnMode, last("sq_acolytes").drop.id], [4, 2, 1]);
    run(1);
    assert.equal(last("sq_guards").bodies, 3);
    assert.deepEqual([Math.round(last("o_relic").objectTimer.running.seconds), last("o_relic").objectTimer.total], [5, 80]);
    assert.equal(life(), null);
  });
});
