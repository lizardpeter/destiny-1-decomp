// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// D1_SANDBOX (#1150): the `sandbox` message on the synthetic two-phase activity. Each command does its
// one thing, bad input changes nothing and says why, and nothing throws. Skips when no built BullShcript
// checkout is found.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession } from "../src/session.mjs";
import { SYNTHETIC_FILES } from "./synthetic.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";

async function start() {
  const bs = await loadBullshcript();
  const s = await ActivitySession.create({
    activity: "test_cine",
    bs,
    emit: () => undefined,
    incidents: new IncidentTable(),
    scripts: new ScriptSet(bs.api, SYNTHETIC_FILES),
  });
  s.handle({ type: "start" });
  s.handle({ key: "7", type: "player_spawned" });
  return s;
}

const sandbox = (s, ...args) => s.handle({ args, type: "sandbox" });
const logs = (msgs) => msgs.filter((m) => m.type === "log" && m.text.startsWith("sandbox: ")).map((m) => m.text);
const squads = (msgs) => msgs.filter((m) => m.type === "rows").flatMap((m) => m.changes).filter((c) => c.kind === "squad");
const phases = (msgs) => msgs.filter((m) => m.type === "phase");

describe("sandbox commands on synthetic scripts", { skip }, () => {
  it("list names the phases, squads and triggers", async () => {
    const out = logs(sandbox(await start(), "list")).join("\n");
    assert.match(out, /phases .*0=test_phase_a 1=test_phase_b/);
    assert.match(out, /squads: .*sq_guard/);
    assert.match(out, /triggers: .*pt_exit/);
  });

  it("place puts the squad down, with its own count or the one asked for", async () => {
    const s = await start();
    const own = squads(sandbox(s, "place", "sq_guard")).at(-1);
    assert.equal(own.state.bodies, 2);
    const asked = squads(sandbox(s, "place", "sq_guard", "5")).at(-1);
    assert.equal(asked.state.bodies, 5);
    assert.equal(asked.state.roster.reduce((a, b) => a + b, 0), 5);
    const capped = squads(sandbox(s, "place", "sq_guard", "99999")).at(-1);
    assert.equal(capped.state.bodies, 0x7fff);
  });

  it("clear takes one squad, or every placed one, off", async () => {
    const s = await start();
    sandbox(s, "place", "sq_guard");
    assert.equal(squads(sandbox(s, "clear", "sq_guard")).at(-1).state.bodies, 0);
    sandbox(s, "place", "sq_guard");
    assert.equal(squads(sandbox(s, "clear", "all")).at(-1).state.bodies, 0);
    assert.match(logs(sandbox(s, "clear", "all")).join(), /cleared 0 placed squads/);
  });

  it("kill reports a placed squad going down, as its client would", async () => {
    const s = await start();
    sandbox(s, "place", "sq_guard");
    assert.match(logs(sandbox(s, "kill", "sq_guard")).join(), /killed .*sq_guard/);
    assert.equal(s.squadReports.size, 1, "the squad counts as reported");
    assert.equal(s.squadDown.size, 1, "and as down");
  });

  it("phase moves the running mission to another phase", async () => {
    const s = await start();
    const out = sandbox(s, "phase", "1");
    assert.equal(phases(out).at(-1)?.index, 1);
    assert.equal(s.runtime.phaseIndex, 1);
  });

  it("trigger fires a player trigger as if crossed", async () => {
    const s = await start();
    sandbox(s, "phase", "1");
    assert.match(logs(sandbox(s, "trigger", "pt_exit")).join(), /pt_exit fired/);
    assert.ok(s.runtime.debugSnapshot().reports.triggersFired.length > 0);
  });

  it("bad input changes nothing and says why, one line each", async () => {
    const s = await start();
    const bad = [
      ["phase", "7"], ["phase", "x"], ["phase"], ["place", "nope"], ["place"], ["place", "sq_guard", "0"],
      ["place", "sq_guard", "-1"], ["place", "sq_guard", "x"], ["place", "sq_guard", "1", "2"], ["clear", "nope"], ["clear"], ["kill"],
      ["trigger", "nope"], ["trigger"], ["frobnicate"], [],
    ];
    for (const args of bad) {
      const out = sandbox(s, ...args);
      assert.equal(logs(out).length, 1, `${args.join(" ")}: ${JSON.stringify(logs(out))}`);
      assert.equal(squads(out).length + phases(out).length, 0, `${args.join(" ")} changed something`);
    }
    assert.equal(s.runtime.phaseIndex, 0);
    assert.equal(logs(s.handle({ type: "sandbox" })).length, 1, "no args field at all");
  });
});
