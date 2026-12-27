// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox's simulated client, findings and page server. Most of it runs against a small made-up session
// (no BullShcript, no content); the last tests use the real one and skip without it.

import assert from "node:assert/strict";
import { request } from "node:http";
import { describe, it } from "node:test";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { inBox, listRows, rowKey, SimClient, walkMap } from "../src/sandbox_client.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor } from "../src/session.mjs";
import { createSandboxServer, headless, makeWorld, serverOptions } from "../tools/sandbox.mjs";
import { SYNTHETIC_FILES } from "./synthetic.mjs";

const TYPES = { Squad: 1, Actor: 2, Object: 4, Sequence: 5, Cinematic: 6, PlayerMonitor: 28, PlayerTrigger: 29, PlayerObjective: 32 };
const BUNDLE = 0xaa;
const ROWS = [
  { typeId: 1, typeIndex: 1, name: "one.sq_a", nameHash: 1, cells: [2] },
  { typeId: 1, typeIndex: 2, name: "one.sq_boss", nameHash: 2, cells: [1], memberNames: [77] },
  { typeId: 1, typeIndex: 3, name: "two.sq_boss", nameHash: 3, cells: [1], memberNames: [77] },
  { typeId: 29, typeIndex: 4, name: "one.pt_door", nameHash: 4 },
  { typeId: 32, typeIndex: 5, name: "one.go", nameHash: 5 },
  { typeId: 44, typeIndex: 6, name: "one.nav", nameHash: 6 },
];
const key = (typeIndex) => rowKey(BUNDLE, ROWS.find((r) => r.typeIndex === typeIndex).typeId, typeIndex);
const item = (typeIndex) => ({ bundle: BUNDLE, typeId: ROWS.find((r) => r.typeIndex === typeIndex).typeId, typeIndex });
const rows = (...changes) => ({ type: "rows", changes: changes.map(([kind, typeIndex, state]) => ({ kind, item: item(typeIndex), state })) });
const placed = (typeIndex, bodies = 1) => ["squad", typeIndex, { bodies, placedAt: 1, wave: 0 }];

// A session that says what `script(msg, say)` returns; it asks about the rows in `polls` on every tick.
function fake(script = () => [], { polls = [], waitingOn = "gate.cleared()" } = {}) {
  class BoundInstance {
    constructor(row) {
      this.row = row;
    }
    invoke() {
      return false;
    }
  }
  const sent = [];
  return {
    sent,
    tickHz: 10,
    types: TYPES,
    bundles: [{ bundle: BUNDLE, rows: ROWS }],
    activity: { phases: [{ name: "one" }, { name: "two" }] },
    api: { fnv1: () => 0, itemKey: (b, i) => `${b}:${i}` },
    bs: { BoundInstance },
    runtime: { now: 0, phaseIndex: 0, debugSnapshot: () => ({ threads: [{ name: "main", state: "waiting", waitingOn }] }) },
    handle(msg) {
      sent.push(msg);
      if (msg.type === "start") return [{ type: "phase", index: 0, name: "one" }, ...script(msg)];
      if (msg.type === "tick") {
        for (const i of polls) new BoundInstance({ bundle: BUNDLE, ...ROWS.find((r) => r.typeIndex === i) }).invoke({ method: "is_triggered" });
      }
      return script(msg);
    },
  };
}

const kinds = (client) => client.findings.map((f) => f.finding);
const boxAt = (x) => ({ c: [x, 0, 0], h: [2, 2, 2], yaw: 0, poly: null });

// The mission used by the determinism and no-map tests: two bodies, then a trigger, then the end.
function mission() {
  let dead = false;
  return (msg) => {
    if (msg.type === "start") return [rows(placed(1, 2), ["playerTrigger", 4, { enabled: true, armedAt: 0 }])];
    if (msg.type === "squad_alive" && msg.count === 0) dead = true;
    if (msg.type === "trigger" && dead) return [{ type: "activity_complete" }];
    return [];
  };
}

describe("the simulated client", () => {
  it("plays a world without a map, the same way every time", () => {
    const run = () => {
      const session = fake(mission(), { polls: [4] });
      const client = new SimClient(session);
      client.start();
      const outcome = client.run(300);
      client.close();
      return { outcome, sent: session.sent, timeline: client.timeline };
    };
    const first = run();
    assert.equal(first.outcome, "complete");
    assert.deepEqual(first, run());
    // The client's own reports: up at the placed count, then down one member at a time, each with its kill incident.
    assert.deepEqual(first.sent.filter((m) => m.type === "squad_alive").map((m) => m.count), [2, 1, 0]);
    assert.equal(first.sent.filter((m) => m.type === "incident" && m.name === "kill").length, 2);
  });

  it("walks the map, trips the armed trigger there and lists the rows", () => {
    const map = { rows: { [key(4)]: { box: boxAt(20) } }, spawns: [{ p: [0, 0, 0] }] };
    const session = fake((msg) => (msg.type === "start" ? [rows(["playerTrigger", 4, { enabled: true, armedAt: 0 }])] : []));
    const client = new SimClient(session, { map });
    client.start();
    client.act({ do: "walk", p: [20, 0] });
    for (let i = 0; i < 20; i++) client.tick();
    assert.equal(session.sent.filter((m) => m.type === "trigger").length, 0);
    for (let i = 0; i < 20; i++) client.tick();
    assert.equal(session.sent.filter((m) => m.type === "trigger").length, 1);
    assert.deepEqual(listRows(session).map((r) => r.kind), ["squad", "squad", "squad", "trigger", "objective"]);
    assert.equal(listRows(session)[0].phase, "one");
    assert.throws(() => client.act({ do: "place", key: key(4) }), /squad/);
    assert.throws(() => client.act({ do: "walk", p: ["a", 1] }), /x,y,z/);
    client.close();
  });
});

describe("findings", () => {
  const play = (script, options = {}, seconds = 100, clientOptions = {}) => {
    const client = new SimClient(fake(script, options), { fight: false, ...clientOptions });
    client.start();
    for (let i = 0; i < seconds * 10; i++) client.tick();
    client.finish();
    client.close();
    return client;
  };
  const atStart = (...changes) => (msg) => (msg.type === "start" ? [rows(...changes)] : []);

  it("stuck names what the scripts wait for and what was never placed", () => {
    const stuck = play(atStart(), { waitingOn: "squad_gone(sq_a)" }).findings.find((f) => f.finding === "stuck");
    assert.equal(stuck.step, "one");
    assert.match(stuck.waits[0].rows.join(), /one\.sq_a: never placed/);
  });

  it("quiet is more than 20 s with no enemy, line or walking", () => {
    const [quiet] = play(atStart(), {}, 30).findings;
    assert.deepEqual([quiet.finding, quiet.from, quiet.to], ["quiet", 0, 30]);
    assert.deepEqual(kinds(play(atStart(placed(1)), {}, 30)), []);
  });

  it("leftover is a step that ends with its enemies alive", () => {
    const script = (msg) => {
      if (msg.type === "start") return [rows(placed(1))];
      return msg.type === "tick" && msg.now === 50 ? [{ type: "phase", index: 1, name: "two" }] : [];
    };
    const found = play(script, {}, 10).findings.find((f) => f.finding === "leftover");
    assert.deepEqual([found.step, found.squads], ["one", ["one.sq_a"]]);
  });

  it("twin is one named boss alive in two squads", () => {
    const found = play(atStart(placed(2), placed(3)), {}, 10).findings.find((f) => f.finding === "twin");
    assert.deepEqual(found.names, ["one.sq_boss", "two.sq_boss"]);
    assert.ok(found.to > found.from);
  });

  it("far_marker and no_marker compare the marker with what the step waits on", () => {
    const armed = ["playerTrigger", 4, { enabled: true, armedAt: 0 }];
    const marked = ["playerObjective", 5, { state: 2, navPoints: [{ ref: { bundle: BUNDLE, typeId: 44, typeIndex: 6 } }] }];
    const map = { rows: { [key(4)]: { box: boxAt(100) }, [rowKey(BUNDLE, 44, 6)]: { places: [{ p: [0, 0, 0] }] } } };
    const far = play(atStart(armed, marked), { polls: [4] }, 15, { map }).findings.filter((f) => f.finding === "far_marker");
    assert.equal(far.length, 1);
    assert.equal(far[0].metres, 100);
    const none = play(atStart(armed), { polls: [4] }, 15).findings.filter((f) => f.finding === "no_marker");
    assert.equal(none.length, 1);
  });
});

describe("geometry", () => {
  it("walks around a gap in the walk map and says when two parts do not meet", () => {
    // Three 10 m squares in a U; the direct line from the first to the last leaves the floor.
    const square = (x, y) => [x, y, 0, x + 10, y, 0, x + 10, y + 10, 0, x, y + 10, 0];
    const verts = [...square(0, 0), ...square(10, 0), ...square(10, 10), ...square(0, 10), ...square(100, 0)];
    const tris = [0, 4, 8, 16].flatMap((b) => [b, b + 1, b + 2, b, b + 2, b + 3]);
    const walk = walkMap([{ verts, tris: [...tris.slice(0, 18), ...tris.slice(18)] }]);
    const path = walk.path([5, 5, 0], [15, 15, 0]);
    assert.deepEqual(path.at(-1), [15, 15, 0]);
    assert.equal(walk.path([5, 5, 0], [105, 5, 0]), null);
    assert.deepEqual(walkMap().path([0, 0, 0], [1, 1, 0]), [[1, 1, 0]]);
  });

  it("knows a turned box and a polygon", () => {
    const box = { c: [0, 0, 0], h: [10, 1, 2], yaw: 90 };
    assert.ok(inBox(box, [0, 8, 0]));
    assert.ok(!inBox(box, [8, 0, 0]));
    assert.ok(!inBox(box, [0, 8, 9]));
    assert.ok(inBox({ ...box, poly: [[0, 0], [4, 0], [0, 4]] }, [1, 1, 0]));
    assert.ok(!inBox({ ...box, poly: [[0, 0], [4, 0], [0, 4]] }, [3, 3, 0]));
  });
});

describe("the server options", () => {
  it("are the sidecar's script knobs of full-game.env, without paths", () => {
    const knobs = serverOptions();
    assert.equal(knobs.D1_AH_SCRIPTS_MEMBER_STATES, "1");
    assert.equal(knobs.D1_SCRIPTS_KILLS_FROM_ALIVE, "1");
    assert.equal(knobs.D1_SCRIPTS_DIR, undefined);
    assert.equal(knobs.D1_AH_SCRIPTS_SIDECAR, undefined);
  });
});

describe("the page server", () => {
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

  it("serves only this computer's page, its own files and small requests", async () => {
    const open = async (request) => {
      const client = new SimClient(fake(), request);
      client.world = request.world;
      client.start();
      return client;
    };
    const server = createSandboxServer({ open, maps: "no-such-folder" });
    await new Promise((done) => server.listen(0, "127.0.0.1", done));
    const { port } = server.address();
    const post = (path, body, headers = {}) => ask(port, path, { method: "POST", headers: { "Content-Type": "application/json", ...headers }, body });
    try {
      assert.equal((await ask(port, "/")).status, 200);
      assert.equal((await ask(port, "/", { headers: { Host: "evil.example" } })).status, 403);
      assert.equal((await ask(port, "/api/worlds", { headers: { Origin: "http://evil.example" } })).status, 403);
      assert.equal((await post("/api/do", '{"do":"play"}', { Origin: "null" })).status, 403);
      assert.equal((await post("/api/do", '{"do":"play"}', { Origin: `http://127.0.0.1:${port}` })).status, 200);
      assert.equal((await post("/api/do", '{"do":"play"}', { "Content-Type": "text/plain" })).status, 415);
      assert.equal((await post("/api/do", `{"do":"${"x".repeat(9000)}"}`)).status, 413);
      assert.equal((await ask(port, "/../package.json")).status, 404);
      assert.equal((await ask(port, "/api/map")).status, 204);
      assert.equal((await post("/api/open", '{"world":"w"}')).status, 200);
      assert.equal(JSON.parse((await ask(port, "/api/rows")).text).length, 5);
      assert.equal((await post("/api/do", '{"do":"advance","seconds":1}')).status, 200);
      assert.equal((await post("/api/do", '{"do":"nothing"}')).status, 400);
    } finally {
      server.closeAllConnections();
      server.close();
    }
  });
});

describe("make the map", () => {
  it("makes the map, then the level, and says in one line why there is no level", async () => {
    const ran = [];
    const run = (fails) => async (tool) => {
      ran.push(tool.replace(/.*[\\/]/, ""));
      if (tool.endsWith(fails)) throw new Error("Traceback\nError: cannot load the Oodle decoder x\nd1-sandbox-geometry: w: failed");
    };
    assert.equal(await makeWorld("w", "no-such-folder", run("nothing")), "");
    assert.deepEqual(ran, ["d1-sandbox-map.py", "d1-sandbox-geometry.py"]);
    assert.equal(await makeWorld("w", "no-such-folder", run("geometry.py")), "No level geometry, walk map only: Error: cannot load the Oodle decoder x");
    await assert.rejects(makeWorld("w", "no-such-folder", run("map.py")), /the map could not be made/);
  });
});

const noRuntime = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";

describe("on the real session", { skip: noRuntime }, () => {
  it("jumps to a step through the host's own sandbox message", async () => {
    const bs = await loadBullshcript();
    const session = await ActivitySession.create({
      activity: "test_cine", bs, emit: () => undefined, incidents: new IncidentTable(), scripts: new ScriptSet(bs.api, SYNTHETIC_FILES),
    });
    const client = new SimClient(session);
    try {
      client.start();
      client.act({ do: "phase", index: 1 });
      client.tick();
      assert.equal(client.snapshot().step.name, "test_phase_b");
    } finally {
      client.close();
    }
  });

  const noContent = bundlesPathFor("strike_starfish") ? false : "no content export (set D1_BUNDLES_DIR)";
  it("plays a strike headless, the same way twice", { skip: noContent }, async () => {
    const run = () => headless({ world: "strike_starfish", maps: "no-such-folder" });
    const first = await run();
    assert.equal(first.summary.outcome, "complete", JSON.stringify(first.summary));
    assert.deepEqual(await run(), first);
  });
});
