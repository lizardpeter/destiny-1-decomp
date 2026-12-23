// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The lab assist (D1_AH_SCRIPTS_ASSIST, synthetic) answers has_report() and
// was_reported_alive() for the squads it stands in for, in a history of its own: a
// real client report wins, and the history resets with the placement and a hard wipe.
// Skips when no built BullShcript checkout is found.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
import { assistFromEnv } from "../src/assist.mjs";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession } from "../src/session.mjs";
import { Sidecar } from "../src/sidecar.mjs";
import { SYNTHETIC_FILES } from "./synthetic.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const phase = "es/testland/test_cine/test_cine_mission2.esp";
const files = SYNTHETIC_FILES.map((file) => file.path !== phase ? file : {
  path: phase,
  text: `@member_counts({grunt: 2})
squad sq_guard
squad sq_after

script init():
    pass

script complete():
    pass

script main():
    sq_guard.place()
    sleep_until(sq_guard.was_reported_alive() and sq_guard.alive_count() == 0)
    sq_after.place()
    sleep_until(sq_guard.has_report() and sq_after.alive_count() > 100)
    sleep(1000)
`,
});

async function start(assist) {
  const bs = await loadBullshcript();
  const s = await ActivitySession.create({
    activity: "test_cine", assist: assist ? assistFromEnv({ D1_AH_SCRIPTS_ASSIST: "3" }).assist : undefined, bs,
    emit: () => undefined, incidents: new IncidentTable(), phaseIndex: 1, scripts: new ScriptSet(bs.api, files),
  });
  assert.deepEqual(s.loaded().compile_errors, []);
  s.handle({ type: "start" });
  s.handle({ key: "1", type: "player_spawned" });
  const trace = [];
  const sidecar = new Sidecar({ env: { D1_SCRIPTS_TRACE_CALLS: "1" }, logLua: false, write: (m) => {
    if (m.type === "trace") trace.push(m.text);
  } });
  const run = (seconds) => {
    for (let i = 0; i < seconds * 30; i++) for (const msg of s.handle({ now: s.ticks + 1, type: "tick" })) sidecar.send(msg);
  };
  const squad = (name) => s.runtime.objects.find((o) => o.row?.typeId === s.types.Squad && o.row.name === name);
  const guard = () => squad("sq_guard") ?? s.runtime.objects.find((o) => o.row?.typeId === s.types.Squad);
  const after = () => s.runtime.objects.some((o) => o.row?.typeId === s.types.Squad && o.row !== guard().row && o.invoke({ args: [], method: "alive_count" })[0] > 0);
  run(1);
  const { bundle, typeIndex } = guard().row;
  const call = (method) => guard().invoke({ args: [], method })[0];
  const flags = () => [call("has_report"), call("was_reported_alive")];
  const report = (count) => s.handle({ bundle, count, type: "squad_alive", type_index: typeIndex });
  return { after, call, flags, report, run, s, trace };
}

describe("lab assist answers the squad report calls", { skip }, () => {
  it("assist off: synthetic counts set neither call and the wait holds", async () => {
    const { after, call, flags, run, s } = await start(false);
    run(20);
    assert.deepEqual(flags(), [false, false]);
    assert.equal(s.assistReports.size, 0);
    assert.equal(after(), false);
    assert.equal(call("alive_count"), 2);
  });

  it("assist on: the wait is released with no client report, and the trace says so", async () => {
    const { after, flags, run, s, trace } = await start(true);
    assert.equal(after(), false);
    run(10);
    assert.ok(after(), JSON.stringify(s.assistList()));
    assert.equal(s.squadReports.size, 0, "the real history stays clean");
    assert.deepEqual(flags(), [true, true]);
    assert.ok(trace.some((line) => /has_report\(\) -> true \(assist\)/.test(line)), trace.join("\n"));
  });

  it("a real report during an assist run wins", async () => {
    const { after, flags, report, run, s } = await start(true);
    report(0);
    run(15);
    assert.equal(after(), false, "a real zero is no alive report: the wait still holds");
    assert.deepEqual(flags(), [true, false]);
    assert.equal(s.squadReports.size, 1);
    report(2);
    report(0);
    run(2);
    assert.deepEqual(flags(), [true, true]);
    assert.ok(after());
  });

  it("the assist history resets when the squad is placed again", async () => {
    const { call, flags, run, s } = await start(true);
    run(10);
    assert.deepEqual(flags(), [true, true]);
    call("place");
    assert.deepEqual(flags(), [false, false]);
    assert.equal(s.assistReports.size, 0);
  });

  it("the assist history resets on a hard wipe", async () => {
    const { flags, run, s } = await start(true);
    run(10);
    assert.deepEqual(flags(), [true, true]);
    assert.equal(s.assistReports.size, 1);
    s.handle({ type: "hard_wipe" });
    assert.equal(s.assistReports.size, 0);
    assert.equal(s.squadReports.size, 0);
  });
});
