// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The sandbox's problem list and log reader, on made-up input, and the script checks over every world.

import assert from "node:assert/strict";
import { existsSync, readFileSync, readdirSync } from "node:fs";
import { join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { hung, parseLog, stateAt } from "../src/sandbox_back.mjs";
import { exitCode, jobsOf } from "../tools/sandbox-cli.mjs";
import { checkWorld, fromBox, scriptLines, scriptName, membersNeverPlaced, timerSteps, waitedNeverPlaced } from "../src/sandbox_check.mjs";

const SCRIPTS = fileURLToPath(new URL("../../../ps4/scripts/56578/", import.meta.url));
const REPO = fileURLToPath(new URL("../../../", import.meta.url));
const noRuntime = findBullshcript() ? false : "no BullShcript checkout (set D1_TIGER_DIR)";

test("a group only waited for is told from one somebody places", () => {
  const lines = (text) => [{ file: "w.es", lines: text.split("\n") }];
  const found = waitedNeverPlaced(lines("squad sq_a\nsquad sq_b\nsquad sq_c\n    sleep_until(not sq_a.is_alive())\n    fight([sq_b])\n    sleep_until(sq_b.alive_count() == 0)\n    x.sq_c.place()\n    if sq_c.is_alive():"));
  assert.deepEqual(found.map((f) => [f.name, f.line]), [["sq_a", 4]]);
  assert.equal(scriptName("phase.sq_a"), "sq_a");
  assert.equal(scriptName("pf_x[0]._squad[1]"), "pf_x");
  const box = { c: [0, 0, 0], h: [10, 2, 2], yaw: 90 };
  assert.equal(Math.round(fromBox(box, [0, 10, 0])), 0);
  assert.equal(Math.round(fromBox(box, [10, 0, 0])), 8);
});

test("a group that stays by its name is listed apart and does not fail the check", async () => {
  const out = [];
  for (const squad of ["one.sq_a", "one.sq_left_snipers", "one_boss.sq_a"]) {
    const client = fakeClient();
    client.rows.get("0x00000001/1/0").name = squad;
    const found = await checkWorld({ world: "strike_vampire", scripts: join(SCRIPTS, "strike_vampire"), api: { loadScriptFolder: () => ({ files: [] }) }, open: async () => client, wipe: false });
    out.push(found.problems.find((p) => p.kind === "no_orders").likely);
  }
  // the phase's own name does not count
  assert.deepEqual(out, [undefined, "on_purpose", undefined]);
  assert.equal(exitCode([{ problems: [{ likely: "on_purpose" }] }]), 0);
  assert.equal(exitCode([{ problems: [{}] }]), 1);
  assert.equal(exitCode([{ problems: [], error: "x" }]), 2);
});

test("a run cut off or scripts that do not compile are problems, and nothing checked is not clean", async () => {
  const client = fakeClient();
  Object.assign(client, { compileErrors: ["a.es:1: what"], run: () => "limit" });
  const found = await checkWorld({ world: "strike_vampire", scripts: join(SCRIPTS, "strike_vampire"), api: { loadScriptFolder: () => ({ files: [] }) }, open: async () => client, wipe: false });
  const kinds = found.problems.filter((p) => !p.likely).map((p) => p.kind);
  assert.ok(kinds.includes("compile") && kinds.includes("unfinished"), kinds.join());
  assert.equal(exitCode(found.problems.length ? [found] : []), 1);
  assert.equal(exitCode([]), 2);
  assert.deepEqual([Number("abc"), 0, -3, 2.9, 4].map(jobsOf), [2, 2, 1, 2, 4]);
});

// A client that did what each entry is about, without a runtime.
function fakeClient({ dies = false } = {}) {
  const squad = { key: "0x00000001/1/0", name: "one.sq_a", kind: "squad", bundle: 1, row: { typeIndex: 0 } };
  const door = { key: "0x00000001/4/1", name: "one.o_gate", kind: "object" };
  const ghost = { key: "0x00000001/4/2", name: "one.o_crate", kind: "object" };
  const client = {
    standIn: false, map: {}, phase: 0, pos: [0, 0, 0], findings: [],
    rows: new Map([squad, door, ghost].map((r) => [r.key, r])),
    session: { defaultTask: { stats: new Map([["1:0", { how: "no-objective", name: "sq_a" }]]) } },
    name: (key) => client.rows.get(key).name,
    stepName: () => "one", boxOf: () => null,
    place: (key) => (key === door.key ? [5, 0, 0] : undefined),
    changed() {}, entered() {}, close() {}, later: (_s, run) => run(), act() {},
    move: () => (client.pos = [10, 0, 0]),
    markers: () => [], waits: [], second() {}, isTransport: () => false,
    run() {
      client.changed({ item: { bundle: 1, typeId: 4, typeIndex: 1 }, kind: "object", state: { present: true, device: { position: 0 } } });
      client.changed({ item: { bundle: 1, typeId: 4, typeIndex: 2 }, kind: "object", state: { present: false, device: { position: 1 } } });
      client.move();
      client.entered({ index: 0 });
      if (!dies) return "complete";
      client.findings.push({ finding: "stuck", step: "one", seconds: 90, waits: [{ on: "x.done()", rows: [] }] });
      return "stuck";
    },
  };
  return client;
}

test("what a run shows is listed with how sure it is and where it is", async () => {
  const scripts = join(SCRIPTS, "strike_vampire");
  let runs = 0;
  const api = { loadScriptFolder: () => ({ files: [] }) };
  const out = await checkWorld({ world: "strike_vampire", scripts, api, open: async () => fakeClient({ dies: ++runs === 2 }) });
  const by = Object.fromEntries(out.problems.filter((p) => p.kind !== "never").map((p) => [p.kind, p]));
  assert.deepEqual(Object.keys(by).sort(), ["never_made", "no_orders", "shut_door", "wipe"]);
  assert.equal(by.no_orders.sure, "seen");
  assert.equal(by.never_made.sure, "maybe");
  assert.deepEqual(by.shut_door.at, [5, 0, 0]);
  assert.match(by.wipe.text, /dying once/);
});

test("scripts that do not compile are listed even when nothing can be simulated", async () => {
  const api = { loadScriptFolder: () => ({ files: [] }) };
  const open = async () => ({ standIn: true, compileErrors: ["a.es:1: expression expected"], close() {} });
  const out = await checkWorld({ world: "strike_vampire", scripts: join(SCRIPTS, "strike_vampire"), api, open });
  assert.ok(out.problems.some((p) => p.kind === "compile"));
  assert.match(out.skipped[0], /no content export/);
});

test("a wait on a member whose group no script places is found, and no world has one now", () => {
  const worlds = readdirSync(SCRIPTS, { withFileTypes: true }).filter((e) => e.isDirectory() && existsSync(join(SCRIPTS, e.name, "es"))).map((e) => e.name);
  for (const world of worlds) assert.deepEqual(membersNeverPlaced(scriptLines(join(SCRIPTS, world), world).files), [], world);
  const files = scriptLines(join(SCRIPTS, "strike_vampire"), "strike_vampire").files;
  const without = files.map((f) => ({ ...f, lines: f.lines.map((l) => l.replace("place_squads([sq_tank, sq_tank_drop]", "place_squads([sq_tank_drop]")) }));
  assert.deepEqual(membersNeverPlaced(without).map((n) => [n.name, n.squad]), [["sq_tank__pilot", "sq_tank"]]);
  const pilot = [{ file: "a.es", lines: ["squad_member sq_ship__pilot", "def ship_in(p):", "    p.place()", "script s():", "    ship_in(sq_ship__pilot)", "    sleep_until(not sq_ship__pilot.is_alive())"] }];
  assert.deepEqual(membersNeverPlaced(pilot), []);
  assert.deepEqual(waitedNeverPlaced([{ file: "a.es", lines: ["squad sq_ship", ...pilot[0].lines, "    sleep_until(ship_gone(sq_ship))"] }]), []);
  for (const world of worlds) assert.deepEqual(waitedNeverPlaced(scriptLines(join(SCRIPTS, world), world).files), [], world);
});

const LOG = (seconds, text) => `2026-01-01T00:${String(Math.floor(seconds / 60)).padStart(2, "0")}:${String(seconds % 60).padStart(2, "0")}.000000Z  INFO x: ${text}`;

test("a log is read back into steps, groups and the longest quiet", () => {
  const log = [
    LOG(0, "script bridge: activity 7 is test_world (3 rows); starting its sidecar"),
    LOG(1, "sidecar: script-host: phase one"),
    LOG(2, "\x1b[32msense\x1b[0m: squad 0x0000abcd/0x1/4 live members 0 -> 3"),
    LOG(2, "sense: squad 0x0000abcd/0x1/4 live members 0 -> 3"),
    LOG(5, "player monitor 0x0000abcd/0x1c/9 count 0 -> 1"),
    LOG(200, 'control: "sandbox clear all"'),
    LOG(201, "sense: squad 0x0000abcd/0x1/4 live members 3 -> 0"),
  ].join("\n");
  const [run] = parseLog(log);
  assert.equal(run.world, "test_world");
  assert.deepEqual(run.events.map((e) => e.kind), ["step", "squad", "monitor", "control", "squad"]);
  assert.equal(run.events[1].key, "0x0000abcd/1/4");
  assert.equal(stateAt(run, 10).squads[0].count, 3);
  assert.equal(stateAt(run, 300).squads.length, 0);
  assert.equal(stateAt(run, 10).inside[0].key, "0x0000abcd/28/9");
  const quiet = hung(run, { files: [{ file: "x/one/a.esp", lines: ["    sleep_until(a.done())"] }] });
  assert.deepEqual([quiet.from, quiet.seconds, quiet.step, quiet.waits[0].line], [5, 196, "one", 1]);
  assert.deepEqual(parseLog("nothing here"), []);
});

// Every world, from its script text alone (the simulated runs need the player's own content: sandbox-cli.mjs check --all).
test("the script checks walk every world and point at real lines", { skip: noRuntime }, async () => {
  const { api } = await loadBullshcript();
  const worlds = readdirSync(SCRIPTS, { withFileTypes: true }).filter((e) => e.isDirectory() && existsSync(join(SCRIPTS, e.name, "es"))).map((e) => e.name);
  assert.ok(worlds.length > 100);
  const length = new Map();
  for (const world of worlds) {
    const dir = join(SCRIPTS, world);
    const found = [...timerSteps(api, dir, world), ...waitedNeverPlaced(scriptLines(dir, world).files)];
    for (const p of found) {
      if (!length.has(p.file)) length.set(p.file, readFileSync(join(REPO, p.file), "utf8").split("\n").length);
      assert.ok(p.line >= 1 && p.line <= length.get(p.file), `${p.file}:${p.line}`);
    }
  }
});
