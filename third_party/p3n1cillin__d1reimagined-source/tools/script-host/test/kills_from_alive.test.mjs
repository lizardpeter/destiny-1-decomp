// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The opt-in derivation of kills from squad_alive drops (D1_SCRIPTS_KILLS_FROM_ALIVE, src/kills_from_alive.mjs). A derivation from the
// client's enemy-status reports, not the client's own kill report. The class tests need nothing; the session tests need BullShcript
// and skip without it. Offline: nothing here says a kill is credited in game.

import assert from "node:assert/strict";
import { describe, it } from "node:test";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { KillsFromAlive, killsFromAliveEnv, minimalKillDetails } from "../src/kills_from_alive.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession } from "../src/session.mjs";
import { SYNTHETIC_FILES } from "./synthetic.mjs";

const SQUAD = 32;
function make(idents = { "1:32": 0x27c686d5 }) {
  const calls = [];
  const k = new KillsFromAlive({
    identOf: (key) => idents[key],
    kill: (d) => calls.push(["kill", d]),
    squadKill: (i) => calls.push(["squad_kill", i]),
  });
  return { calls, k };
}
const placed = (k, at, extra = {}) => k.onChange({ kind: "squad", item: { bundle: 1, typeId: 1, typeIndex: SQUAD }, state: { bodies: 3, placedAt: at, ...extra } }, 1);
const killed = (k, at, v) => k.onChange({ kind: "squad", item: { bundle: 1, typeId: 1, typeIndex: SQUAD }, state: { bodies: 3, placedAt: at, killed: v } }, 1);

describe("kills derived from squad_alive drops", () => {
  it("credits nothing for a squad the script took away with remove(), until it is placed again", () => {
    const { calls, k } = make();
    placed(k, 1);
    k.onAlive("1:32", 3);
    k.onChange({ kind: "squad", item: { bundle: 1, typeId: 1, typeIndex: SQUAD }, state: { bodies: 0, placedAt: 1 } }, 1);
    assert.equal(k.onAlive("1:32", 0), 0);
    assert.equal(calls.length, 0);
    placed(k, 2);
    k.onAlive("1:32", 3);
    assert.equal(k.onAlive("1:32", 2), 1);
  });

  it("credits each lost member with squad_kill (when the row has an identifier) and kill", () => {
    const { calls, k } = make();
    assert.equal(k.onAlive("1:32", 3), 0);
    assert.equal(k.onAlive("1:32", 2), 1);
    assert.deepEqual(calls, [["squad_kill", 0x27c686d5], ["kill", minimalKillDetails()]]);
  });

  it("credits every lost member of a drop of several in one report (3 -> 0)", () => {
    const { calls, k } = make();
    k.onAlive("1:32", 0);
    k.onAlive("1:32", 3);
    assert.equal(k.onAlive("1:32", 0), 3);
    assert.equal(calls.filter((c) => c[0] === "squad_kill").length, 3);
    assert.equal(calls.filter((c) => c[0] === "kill").length, 3);
  });

  it("credits only a kill for a squad whose row has no import identifier", () => {
    const { calls, k } = make({});
    k.onAlive("1:32", 2);
    k.onAlive("1:32", 1);
    assert.deepEqual(calls.map((c) => c[0]), ["kill"]);
  });

  it("never credits the first report, a rise or the same count", () => {
    const { calls, k } = make();
    assert.equal(k.onAlive("1:32", 1), 0, "first report, even a low one");
    assert.equal(k.onAlive("1:32", 3), 0, "a rise");
    assert.equal(k.onAlive("1:32", 3), 0, "the same count");
    assert.equal(calls.length, 0);
  });

  it("restarts the count when the script places the squad again", () => {
    const { calls, k } = make();
    placed(k, 100);
    k.onAlive("1:32", 3);
    k.onAlive("1:32", 2);
    assert.equal(calls.length, 2);
    placed(k, 900);
    assert.equal(k.onAlive("1:32", 0), 0, "the first report after a place is a first report");
    assert.equal(k.onAlive("1:32", 3), 0);
    assert.equal(calls.length, 2);
    assert.equal(k.onAlive("1:32", 2), 1, "and later drops count again");
  });

  it("does not restart on a row change that is not a new place", () => {
    const { calls, k } = make();
    placed(k, 100);
    k.onAlive("1:32", 3);
    placed(k, 100, { task: 2 }); // a task change, same placedAt
    assert.equal(k.onAlive("1:32", 1), 2);
    assert.equal(calls.filter((c) => c[0] === "kill").length, 2);
  });

  it("does not credit the drop that follows the script's own squad.kill(), until it is placed again", () => {
    const { calls, k } = make();
    placed(k, 100);
    k.onAlive("1:32", 3);
    killed(k, 100, 1);
    assert.equal(k.onAlive("1:32", 0), 0);
    k.onAlive("1:32", 2);
    assert.equal(k.onAlive("1:32", 0), 0, "still the script's squad");
    assert.equal(calls.length, 0);
    placed(k, 700, {});
    k.onAlive("1:32", 3);
    assert.equal(k.onAlive("1:32", 2), 1, "placed again: credited again");
  });

  it("forgets everything when the rows are cleared or the phase is reset", () => {
    const { calls, k } = make();
    k.onAlive("1:32", 3);
    k.onCleared([{ bundle: 1, typeId: 1, typeIndex: SQUAD }]);
    assert.equal(k.onAlive("1:32", 1), 0);
    k.onAlive("1:32", 3);
    k.reset();
    assert.equal(k.onAlive("1:32", 0), 0);
    assert.equal(calls.length, 0);
  });

  it("ignores rows that are not squads", () => {
    const { calls, k } = make();
    k.onChange({ kind: "object", item: { bundle: 1, typeId: 4, typeIndex: SQUAD }, state: { killed: 1, placedAt: 1 } }, 1);
    k.onAlive("1:32", 2);
    k.onAlive("1:32", 1);
    assert.equal(calls.length, 2);
  });
});

describe("the knob", () => {
  it("is on only for 1", () => {
    assert.equal(killsFromAliveEnv({}), false);
    assert.equal(killsFromAliveEnv({ D1_SCRIPTS_KILLS_FROM_ALIVE: "" }), false);
    assert.equal(killsFromAliveEnv({ D1_SCRIPTS_KILLS_FROM_ALIVE: "0" }), false);
    assert.equal(killsFromAliveEnv({ D1_SCRIPTS_KILLS_FROM_ALIVE: "1" }), true);
  });
});

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
async function session(extra = {}) {
  const bs = await loadBullshcript();
  return ActivitySession.create({ activity: "test_cine", bs, emit: () => undefined, incidents: new IncidentTable(), scripts: new ScriptSet(bs.api, SYNTHETIC_FILES), ...extra });
}

describe("the session", { skip }, () => {
  const alive = (s, count) => s.handle({ bundle: 5, count, type: "squad_alive", type_index: 2 });
  it("with the knob off, squad_alive reports reach no kill listener", async () => {
    const s = await session();
    assert.equal(s.kills, undefined);
    s.handle({ type: "start" });
    let kills = 0, squadKills = 0;
    s.runtime.reportKill = () => (kills += 1);
    s.runtime.reportSquadKill = () => (squadKills += 1);
    alive(s, 3);
    alive(s, 0);
    assert.deepEqual([kills, squadKills], [0, 0]);
  });

  it("with the knob on, a drop reaches reportKill once per lost member (no identifier here: no reportSquadKill)", async () => {
    const s = await session({ killsFromAlive: true });
    s.handle({ type: "start" });
    let kills = 0, squadKills = 0;
    s.runtime.reportKill = () => (kills += 1);
    s.runtime.reportSquadKill = () => (squadKills += 1);
    alive(s, 3);
    alive(s, 3);
    alive(s, 0);
    assert.deepEqual([kills, squadKills], [3, 0]);
  });
});
