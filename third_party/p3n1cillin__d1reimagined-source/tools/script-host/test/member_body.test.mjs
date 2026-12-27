// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the client last said of a named member is of that body only: a hard wipe and a new placement of its squad forget
// its health (src/session.mjs forgetBody). A made-up mission, offline: no emulator, no client.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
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
    path: "es/testland/test_body/test_body.es",
    text: `@activity_bundle("test_body")
@activity("test_body")
@start_slice("test_hall", "test_phase")
@phase("test_phase", "test_hall")
test_body_mission1 test_phase

@startup()
script ss_test_body():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
`,
  },
  {
    path: "es/testland/test_body/test_body_mission1.esp",
    text: `squad sq_king
squad_member sq_king__king

script init():
    pass

script complete():
    pass

script main():
    sq_king.place()
    sleep(5)
    sq_king.remove()
    sleep(1)
    sq_king.place()
    sleep(600)
`,
  },
];

describe("a named member's last report is forgotten with its body", { skip }, () => {
  async function start() {
    const bs = await loadBullshcript();
    const make = (bundles) => ActivitySession.create({ activity: "test_body", bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts: new ScriptSet(bs.api, FILES) });
    const session = await make((await make()).bundles); // (the stand-in bundles, taken for the content's: members are only looked for there)
    assert.deepEqual(session.loaded().compile_errors, []);
    const { bundle, rows } = session.bundles.find((b) => b.rows.some((r) => r.name.endsWith("sq_king__king")));
    const row = rows.find((r) => r.name.endsWith("sq_king__king"));
    session.handle({ type: "start" });
    session.handle({ key: "1", type: "player_spawned" });
    let tick = 0;
    const run = (seconds) => {
      for (let i = 0; i < seconds * session.tickHz; i++) session.handle({ now: ++tick, type: "tick" });
    };
    const health = () => session.runtime.world.at(session.api.itemKey(bundle, row.typeIndex))?.actorHealth;
    const report = () => session.handle({ bundle, fraction: 0, type: "actor_health", type_index: row.typeIndex });
    const bound = () => session.runtime.world.at(session.api.itemKey(bundle, row.typeIndex))?.actorBound;
    const died = () => session.handle({ bundle, failed: true, generation: 1, type: "actor_state", type_index: row.typeIndex });
    return { bound, died, health, report, run, session };
  }

  it("when its squad is removed and placed again (the old body's 0 is not the new one's)", async () => {
    const { health, report, run } = await start();
    run(1);
    report();
    assert.equal(health(), 0);
    run(10);
    assert.equal(health(), undefined);
  });

  it("when the party wipes after its own report said it died (actor_state)", async (t) => {
    const was = process.env.D1_AH_SCRIPTS_MEMBER_STATES;
    process.env.D1_AH_SCRIPTS_MEMBER_STATES = "1";
    t.after(() => {
      if (was === undefined) delete process.env.D1_AH_SCRIPTS_MEMBER_STATES;
      else process.env.D1_AH_SCRIPTS_MEMBER_STATES = was;
    });
    const { bound, died, run, session } = await start();
    run(10);
    died();
    assert.deepEqual(bound(), { flag7: true, flag8: false });
    session.handle({ type: "hard_wipe" });
    assert.equal(bound(), undefined);
  });

  it("when the party wipes", async () => {
    const { health, report, run, session } = await start();
    run(10);
    report();
    assert.equal(health(), 0);
    session.handle({ type: "hard_wipe" });
    assert.equal(health(), undefined);
  });
});
