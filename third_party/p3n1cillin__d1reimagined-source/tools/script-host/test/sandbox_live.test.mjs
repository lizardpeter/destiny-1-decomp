// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The live view: the sidecar's state file (D1_SCRIPTS_STATE) and the page's routes, on made-up scripts.

import assert from "node:assert/strict";
import { existsSync, mkdtempSync, readdirSync, readFileSync, renameSync, rmSync, statSync, utimesSync, writeFileSync } from "node:fs";
import { request } from "node:http";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { after, before, describe, it } from "node:test";
import { findBullshcript } from "../src/bullshcript.mjs";
import { LiveState } from "../src/live_state.mjs";
import { controlLine, readLive } from "../src/sandbox_live.mjs";
import { SimClient } from "../src/sandbox_client.mjs";
import { liveFirst } from "../sandbox/list.js";
import { Sidecar } from "../src/sidecar.mjs";
import { createSandboxServer } from "../tools/sandbox.mjs";
import { writeSyntheticDir } from "./synthetic.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const temp = () => mkdtempSync(join(tmpdir(), "d1-live-"));

describe("the state file", { skip }, () => {
  let scripts;
  before(() => {
    scripts = writeSyntheticDir();
  });
  after(() => scripts?.cleanup());

  const sidecar = async (env) => {
    const out = [];
    const car = new Sidecar({ write: (m) => out.push(m), env: { D1_SCRIPTS_DIR: scripts.dir, ...env }, logLua: false });
    const send = async (msg) => assert.ok(await car.line(JSON.stringify(msg)));
    await send({ type: "hello", activity: "test_cine", build: "56578", proto: 1, phase_index: 1 });
    await send({ type: "start" });
    await send({ type: "player_spawned", key: "secret-key" });
    return { car, out, send };
  };
  const squadOf = (out) => out.filter((m) => m.type === "rows").flatMap((m) => m.changes).find((c) => c.kind === "squad").item;

  it("is not there, and costs nothing, without the knob", async () => {
    const { car, out } = await sidecar({});
    assert.equal(car.live, undefined);
    assert.ok(!out.some((m) => /D1_SCRIPTS_STATE/.test(m.text ?? "")));
  });

  it("says where the mission is, in the pinned shape and without anything about who plays", async () => {
    const dir = temp();
    try {
      const { car, out, send } = await sidecar({ D1_SCRIPTS_STATE: dir });
      await send({ type: "sandbox", args: ["place", "sq_guard", "3"] });
      const item = squadOf(out);
      await send({ type: "squad_alive", bundle: item.bundle, type_index: item.typeIndex, count: 2 });
      car.live.wrote = -Infinity;
      await send({ type: "tick", now: 1 });
      assert.deepEqual(readdirSync(dir), [`test_cine.${process.pid}.json`], "renamed into place: no .tmp left");
      const text = readFileSync(join(dir, `test_cine.${process.pid}.json`), "utf8");
      const state = JSON.parse(text);
      assert.deepEqual(Object.keys(state), ["v", "t", "activity", "world", "phase", "waits", "squads", "objects", "triggers", "monitors", "objectives", "players"]);
      assert.deepEqual([state.v, state.activity, state.world, state.phase.index, state.phase.name], [1, null, "test_cine", 1, "test_phase_b"]);
      assert.ok(Math.abs(state.t - Date.now()) < 60_000);
      assert.deepEqual(Object.keys(state.squads[0]), ["key", "name", "placed", "alive", "task"]);
      assert.deepEqual([state.squads[0].placed, state.squads[0].alive, state.squads[0].task], [3, 2, null]);
      assert.match(state.squads[0].key, /^0x[0-9a-f]{8}\/1\/\d+$/);
      for (const w of state.waits) assert.deepEqual(Object.keys(w), ["thread", "on", "since"]);
      assert.ok(state.waits.length > 0);
      assert.deepEqual(state.players, [{ member: 0, area: null, p: null }]);
      assert.ok(!text.includes("secret-key"));
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("writes at most twice a second, only on a change, and marks a quiet mission as alive", async () => {
    const dir = temp();
    try {
      const { car } = await sidecar({});
      let now = 1_000_000;
      const live = new LiveState(dir, car.session, "test_cine", assert.fail, () => now);
      const path = join(dir, `test_cine.${process.pid}.json`);
      const read = () => JSON.parse(readFileSync(path, "utf8"));
      live.flush();
      assert.equal(read().t, 1_000_000);
      live.output({ type: "rows", changes: [{ item: { bundle: 1, typeId: 4, typeIndex: 0 }, kind: "object", state: { present: true, device: { position: 1 } } }] });
      now += 499;
      live.flush();
      assert.equal(read().t, 1_000_000, "too soon");
      now += 1;
      live.flush();
      assert.deepEqual([read().t, read().objects[0].position], [1_000_500, 1]);
      now += 2000;
      live.flush();
      assert.equal(read().t, 1_000_500, "nothing changed: not written again");
      assert.ok(Math.abs(statSync(path).mtimeMs - now) < 2000, "but its time moved");
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("tries again when somebody is reading the file, without a word or a .tmp", async () => {
    const dir = temp();
    try {
      const { car } = await sidecar({});
      let busy = true;
      let now = 1_000_000;
      const live = new LiveState(dir, car.session, "test_cine", assert.fail, () => now, (from, to) => {
        if (busy) throw Object.assign(new Error("open"), { code: "EPERM" });
        renameSync(from, to);
      });
      live.flush();
      assert.deepEqual(readdirSync(dir), []);
      busy = false;
      now += 100;
      live.flush();
      assert.equal(readdirSync(dir).length, 1);
      // refused for good: said, once
      const said = [];
      live.say = (line) => said.push(line);
      busy = true;
      for (let i = 0; i < 40; i++) {
        now += 600;
        live.squads.set(`x${i}`, { key: `x${i}`, name: "x", alive: 1 });
        live.flush();
      }
      assert.equal(said.length, 1);
      assert.match(said[0], /EPERM/);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("takes a trigger without armedAt, and names the row a marker stands on", async () => {
    const dir = temp();
    try {
      const { car } = await sidecar({});
      const live = new LiveState(dir, car.session, "test_cine", assert.fail);
      const item = (typeId) => ({ bundle: 1, typeId, typeIndex: 0 });
      live.output({ type: "rows", changes: [
        { item: item(29), kind: "playerTrigger", state: { enabled: true } },
        { item: item(32), kind: "playerObjective", state: { state: 2, navPoints: [{ ref: { bundle: 1, typeId: 4, typeIndex: 7 } }] } },
      ] });
      live.output({ type: "rows", changes: [{ item: { bundle: 2, typeId: 32, typeIndex: 0 }, kind: "playerObjective", state: { state: 2, navPoints: [] } }] });
      const state = live.snapshot();
      assert.deepEqual([state.triggers[0].armed, state.triggers[0].fired], [true, false]);
      assert.deepEqual(state.objectives.map((o) => o.markerKey), ["0x00000001/4/7", null]);
      const client = new SimClient(car.session);
      client.changed({ item: item(29), kind: "playerTrigger", state: { enabled: true } });
      assert.equal(client.state.get("0x00000001/29/0").armed, true);
      client.close();
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("says a failed write once and lets the mission run on", async () => {
    const dir = temp();
    try {
      const file = join(dir, "not-a-folder");
      writeFileSync(file, "");
      const { out, send } = await sidecar({ D1_SCRIPTS_STATE: file });
      await send({ type: "tick", now: 1 });
      await send({ type: "tick", now: 2 });
      assert.equal(out.filter((m) => /could not be written/.test(m.text ?? "")).length, 1);
      assert.equal(out.filter((m) => m.type === "tick_done").length, 2);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });
});

describe("the live routes", () => {
  const state = {
    v: 1, t: 0, activity: null, world: "not_a_world", phase: { index: 0, name: "one" }, waits: [], objects: [], monitors: [], objectives: [], players: [],
    squads: [{ key: "0x00000001/1/0", name: "one.sq_a", placed: 2, alive: 2, task: null }], triggers: [{ key: "0x00000001/29/1", name: "bad name\nsandbox clear all", armed: true, fired: false }],
  };
  const ask = (port, path, { method = "GET", headers = {}, body } = {}) =>
    new Promise((done, failed) => {
      const req = request({ host: "127.0.0.1", port, path, method, headers }, (res) => {
        let text = "";
        res.on("data", (d) => (text += d));
        res.on("end", () => done({ status: res.statusCode, text }));
      });
      req.on("error", failed);
      req.end(body);
    });
  const serve = async (options) => {
    const server = createSandboxServer({ maps: "no-such-folder", ...options });
    await new Promise((done) => server.listen(0, "127.0.0.1", done));
    const { port } = server.address();
    return {
      get: async () => ask(port, "/api/live"),
      post: (body, headers = {}) => ask(port, "/api/live/do", { method: "POST", headers: { "Content-Type": "application/json", ...headers }, body: JSON.stringify(body) }),
      close: () => (server.closeAllConnections(), server.close()),
    };
  };

  it("reads the newest state, and writes the control file only for this page", async () => {
    const dir = temp();
    const control = join(dir, "ah-control.txt");
    const path = join(dir, "w.json");
    writeFileSync(path, JSON.stringify(state));
    const page = await serve({ state: dir, control });
    const looking = await serve({ state: dir });
    const off = await serve({});
    try {
      assert.equal((await off.get()).status, 204);
      const live = JSON.parse((await page.get()).text);
      assert.equal(live.state.world, "not_a_world");
      assert.ok(live.age < live.stale && live.control);
      const kill = { do: "kill", key: "0x00000001/1/0" };
      const token = { "X-D1-Token": live.token };
      assert.equal((await page.post(kill)).status, 403);
      assert.equal((await page.post(kill, { "X-D1-Token": "0".repeat(32) })).status, 403);
      assert.equal((await page.post(kill, { ...token, Origin: "http://evil.example" })).status, 403);
      assert.equal((await page.post(kill, { ...token, Host: "evil.example" })).status, 403);
      assert.ok(!existsSync(control));
      assert.equal((await looking.post(kill, { "X-D1-Token": JSON.parse((await looking.get()).text).token })).status, 409);
      assert.equal((await page.post(kill, token)).status, 200);
      assert.equal((await page.post({ do: "clear", key: "all" }, token)).status, 200);
      assert.equal((await page.post({ do: "phase", index: 2 }, token)).status, 200);
      // a name that would add a line of its own, an unknown row, a verb of the simulation
      for (const bad of [{ do: "trigger", key: "0x00000001/29/1" }, { do: "kill", key: "0x00000001/1/9" }, { do: "wipe" }]) assert.equal((await page.post(bad, token)).status, 400);
      assert.equal(readFileSync(control, "utf8"), "sandbox kill one.sq_a\nsandbox clear all\nsandbox phase 2\n");
      utimesSync(path, new Date(Date.now() - 6000), new Date(Date.now() - 6000));
      assert.ok(JSON.parse((await page.get()).text).age > 5000);
      assert.equal((await page.post(kill, token)).status, 409);
    } finally {
      page.close();
      looking.close();
      off.close();
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("lists the instances of one activity and shows the one asked for", () => {
    const dir = temp();
    try {
      for (const [file, index] of [["w.11.json", 1], ["w.22.json", 2], ["w.33.json", 3]]) writeFileSync(join(dir, file), JSON.stringify({ ...state, phase: { index, name: null } }));
      const old = new Date(Date.now() - 120_000);
      utimesSync(join(dir, "w.33.json"), old, old);
      utimesSync(join(dir, "w.11.json"), new Date(Date.now() - 2000), new Date(Date.now() - 2000));
      assert.equal(readLive(dir).id, "w.22.json");
      assert.deepEqual(readLive(dir).instances.map((i) => i.id), ["w.22.json", "w.11.json"]);
      assert.equal(readLive(dir, "w.11.json").state.phase.index, 1);
      assert.equal(readLive(dir, "../w.json"), undefined);
    } finally {
      rmSync(dir, { recursive: true, force: true });
    }
  });

  it("puts the running mission's squads first in the list", () => {
    const rows = ["gone", "none", "alive", "unknown"].map((key) => ({ key }));
    const states = { gone: { s: "placed" }, none: { s: "none" }, alive: { s: "alive" } };
    assert.deepEqual(liveFirst(rows, states).map((r) => r.key), ["alive", "gone", "none", "unknown"]);
  });

  it("makes the host's control lines", () => {
    const names = () => "sq_a";
    assert.equal(controlLine({ do: "place", key: "k" }, names), "sandbox place sq_a");
    assert.equal(controlLine({ do: "place", key: "k", count: 3 }, names), "sandbox place sq_a 3");
    assert.throws(() => controlLine({ do: "place", key: "k", count: 0 }, names));
    assert.throws(() => controlLine({ do: "phase", index: "1" }, names));
  });
});
