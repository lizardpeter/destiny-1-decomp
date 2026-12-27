// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every Ghost console's scan ends (src/console_scans.mjs): the rule on made-up rows (needs nothing private), and, with the
// content export (skipped without it), a walk of every script's interactables and replays of a console that has no scan order
// of its own, used by each of the client's two reports and by the lab assist. Nothing here says a Ghost comes back in game.

import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { ConsoleScans, SCAN_SECONDS } from "../src/console_scans.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const types = { Object: 4, ObjectFilter: 5 };

// One console (row 1), one carry object (row 3) and one standalone object (row 4).
const ROWS = [
  { typeId: 4, typeIndex: 1, name: "phase.pf_a._object" },
  { typeId: 5, typeIndex: 2, name: "phase.pf_a._object_filter" },
  { typeId: 4, typeIndex: 3, name: "pf_carry.interact_object" },
  { typeId: 4, typeIndex: 4, name: "o_chest" },
];

function world(scripts = []) {
  const state = () => ({ present: true, incarnation: 1, devicePosition: 0, deviceRevision: 0, interactableUsedStamp: 0, interactableFilter: {} });
  const objects = [1, 3, 4].map((typeIndex) => ({ row: { bundle: 7, typeId: 4, typeIndex }, objectRow: { interacted: false } }));
  const runtime = { now: 0, objects, context: { objectStates: new Map(objects.map((o) => [`7:4:${o.row.typeIndex}`, state()])) } };
  const orders = [];
  const order = (handle, [position]) => {
    const s = runtime.context.objectStates.get(`7:4:${handle.row.typeIndex}`);
    s.devicePosition = position;
    s.deviceRevision += 1;
    orders.push([runtime.now, handle.row.typeIndex, position]);
  };
  const scans = new ConsoleScans({ nativeRegistry: { lookup: () => order } }, runtime, [{ bundle: 7, rows: ROWS }], types, scripts, () => undefined);
  const run = (seconds, ended = false) => {
    for (let i = 0; i < seconds * 10; i++) {
      runtime.now = Math.round((runtime.now + 0.1) * 10) / 10;
      scans.tick(ended);
    }
  };
  const use = (typeIndex = 1) => scans.used({ bundle: 7, typeIndex });
  return { runtime, scans, orders, run, use, state: (i = 1) => runtime.context.objectStates.get(`7:4:${i}`), script: (p) => order(objects[0], [p]) };
}

describe("the console rule", () => {
  it("orders 1 six seconds after a use, once", () => {
    const w = world();
    w.use();
    w.run(SCAN_SECONDS - 0.1);
    assert.deepEqual(w.orders, []);
    w.run(20);
    assert.deepEqual(w.orders, [[SCAN_SECONDS, 1, 1]]);
  });
  it("stays out when a script orders a part position and then 1", () => {
    const w = world();
    w.use();
    w.script(0.3);
    w.run(3);
    w.script(1);
    w.run(10);
    assert.deepEqual(w.orders.map((o) => o[2]), [0.3, 1]);
  });
  it("stays out with a ready position given before the use", () => {
    const w = world();
    w.script(0.5);
    w.use();
    w.run(10);
    assert.deepEqual(w.orders.map((o) => o[2]), [0.5]);
  });
  it("leaves a console the scripts order themselves, however late their order comes", () => {
    for (const text of ["pf_a.scan(0.3, 18)", "    pf_a._object.set_device_position(1)"]) {
      const w = world([text]);
      w.use();
      w.run(30);
      assert.deepEqual(w.orders, [], text);
    }
  });
  it("is cancelled by a wipe, a rebuilt object, a cleared row and the activity's end", () => {
    for (const cancel of [(w) => w.scans.forget(), (w) => (w.state().incarnation += 1), (w) => w.scans.cleared([{ bundle: 7, typeId: 4, typeIndex: 1 }])]) {
      const w = world();
      w.use();
      cancel(w);
      w.run(10);
      assert.deepEqual(w.orders, []);
    }
    const w = world();
    w.use();
    w.run(10, true);
    assert.deepEqual(w.orders, []);
  });
  it("works again for a second use after a completed one, and not for a repeated report of the same use", () => {
    const w = world();
    w.use();
    w.run(10);
    w.use(); // the client's latch again
    w.run(10);
    assert.equal(w.orders.length, 1);
    w.state().interactableUsedStamp += 1; // the script's clear() re-arms it
    w.use();
    w.run(10);
    assert.deepEqual(w.orders.map((o) => o[2]), [1, 1]);
  });
  it("leaves carry objects, standalone objects and consoles that are not offered", () => {
    const w = world();
    w.use(3);
    w.use(4);
    delete w.state().interactableFilter;
    w.use(1);
    w.run(10);
    assert.deepEqual(w.orders, []);
  });
});

// --- every script -----------------------------------------------------------------------------------------------------------

// Interactables a script declares on a standalone object, which the rule cannot see.
const STANDALONE_CONSOLES = { scan_use: "o_scanogre", _use_forge: "o_ghost_forge_interactable" }; // ordered by their own script
const NOT_CONSOLES = /^(chest_use|_open|_use_horn|_use_bomb[12]|_use[01]|_pod_use|_control[1-6])$/; // chests, pick-ups, levers, a door

const filesOf = (dir) =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? filesOf(join(dir, e.name)) : /\.(es|esp|esu)$/.test(e.name) ? [{ name: e.name, text: readFileSync(join(dir, e.name), "utf8").replaceAll("\r\n", "\n") }] : []);

const skip = bundlesPathFor("act_venus_m01_engineering", process.env) ? false : "no content export (set D1_BUNDLES_DIR)";

describe("every console of every script", { skip }, () => {
  it("is called back by its script or by the rule", () => {
    const counts = { consoles: 0, ownOrder: 0, rule: 0, script: 0 };
    const unexplained = [];
    for (const world of readdirSync(SCRIPTS, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
      const files = filesOf(join(SCRIPTS, world));
      const all = files.map((f) => f.text).join("\n");
      // classes that offer an object `_object` through an interactable, and their instances
      const classes = files.filter((f) => f.name.endsWith(".esu") && /^object _object$/m.test(f.text) && /^interactable _use$/m.test(f.text)).map((f) => f.name.slice(0, -4));
      const instances = new Set(classes.flatMap((c) => [...all.matchAll(new RegExp(`^${c} ([a-z0-9_]+)$`, "gmi"))].map((m) => m[1])));
      const direct = new Set([...all.matchAll(/^interactable ([a-z0-9_]+)$/gm)].map((m) => m[1]).filter((n) => n !== "_use"));
      if (instances.size === 0 && direct.size === 0) continue;
      const path = bundlesPathFor(world, process.env);
      if (!path) continue;
      const { bundles } = readBundlesFile(path);
      const scans = new ConsoleScans(undefined, {}, bundles, types, files.map((f) => f.text), () => undefined);
      const covered = [...scans.names.values()];
      for (const n of instances) {
        counts.consoles++;
        const own = new RegExp(`\\b${n}(\\.scan(?:_standing)?\\(|\\._object\\.set_device_position\\()`).test(all);
        const ends = new RegExp(`\\b${n}(\\.scan(?:_standing)?\\(|\\._object\\.set_device_position\\(1\\))`).test(all);
        if (own && !ends) unexplained.push(`${world}: ${n} is ordered and never to 1`); // the rule leaves it to its script
        else if (own) counts.ownOrder++;
        else if (covered.some((row) => row === `${n}._object` || row.endsWith(`.${n}._object`))) counts.rule++;
        else unexplained.push(`${world}: ${n}`);
      }
      for (const n of direct) {
        const object = STANDALONE_CONSOLES[n];
        if (object) {
          counts.consoles++;
          counts.script++;
          assert.match(all, new RegExp(`\\b${object}\\.set_device_position\\(1\\)`), `${world}: ${n}`);
        } else if (!NOT_CONSOLES.test(n)) unexplained.push(`${world}: ${n} (standalone)`);
      }
    }
    console.log(`# consoles ${JSON.stringify(counts)}`);
    assert.deepEqual(unexplained, []);
    assert.equal(counts.script, Object.keys(STANDALONE_CONSOLES).length);
    assert.ok(counts.consoles >= 70, JSON.stringify(counts));
  });
});

// --- replays ------------------------------------------------------------------------------------------------------------------

// A mission run with the lab assist (ours) until the console `console` is offered, then `use` sends the player's use; returns
// the console's position orders, [seconds after the use, position].
async function replay(activity, console_, use, kinds = ["squad", "trigger", "cinematic", "ready"]) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(activity, process.env));
  const found = bundles.bundles.flatMap(({ bundle, rows }) => rows.filter((r) => r.name?.endsWith(`${console_}._object`)).map((row) => ({ bundle, row })));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, activity)), bundles);
  const session = await ActivitySession.create({
    activity,
    assist: { kinds: new Set(kinds), seconds: 5 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    phaseIndex: 0,
    scripts: synth.scripts,
  });
  const orders = [];
  let used;
  let offered;
  const take = (messages, t) => {
    for (const m of messages) {
      for (const c of m.type === "rows" ? m.changes : []) {
        const hit = c.kind === "object" && found.find((f) => f.bundle >>> 0 === c.item.bundle >>> 0 && f.row.typeIndex === c.item.typeIndex);
        if (!hit) continue;
        if (c.state.interactable && !offered) offered = { ...hit, stamp: c.state.interactable.used.stamp };
        const p = c.state.device?.position;
        if (p && orders.at(-1)?.[2] !== c.state.device.revision) orders.push([t, p, c.state.device.revision]);
      }
    }
  };
  take(session.handle({ type: "start" }), 0);
  take(session.handle({ key: "0", type: "player_spawned" }), 0);
  for (let tick = 1; tick <= 900 * session.tickHz; tick++) {
    const t = tick / session.tickHz;
    take(session.handle({ now: tick, type: "tick" }), t);
    if (offered && used === undefined) {
      used = t;
      if (use) take(session.handle(use(offered)), t);
    }
    if (used !== undefined && t > used + 2 * SCAN_SECONDS) break;
  }
  assert.ok(offered, `${console_} was offered`);
  return orders.map(([t, p]) => [Math.round((t - used) * 10) / 10, p]);
}

describe("a console with no scan order of its own", { skip }, () => {
  const calledBack = (orders) => {
    assert.deepEqual(orders.map((o) => o[1]), [1], JSON.stringify(orders));
    assert.ok(Math.abs(orders[0][0] - SCAN_SECONDS) < 1, JSON.stringify(orders));
  };
  const W = "mission_pitbull";
  const N = "pitbull_atrium_open_door_placement";
  it("is called back after the interaction report", async () => {
    calledBack(await replay(W, N, ({ row }) => ({ names: [row.nameHash, row.importIdent], type: "interaction" })));
  });
  it("is called back after the used latch", async () => {
    calledBack(await replay(W, N, ({ bundle, row, stamp }) => ({ bundle, type_index: row.typeIndex, type: "interactable", used: true, used_stamp: stamp })));
  });
  it("is called back after the lab assist's use", async () => {
    const orders = await replay(W, N, undefined, ["squad", "trigger", "cinematic", "ready", "interactable"]);
    assert.deepEqual(orders.map((o) => o[1]), [1], JSON.stringify(orders));
  });
});

describe("The Dust Palace doors' consoles", () => {
  it("go to a part position at the use and to 1 before the console is removed", () => {
    const part = [0.2, 0.2, 0.1, 0.4];
    for (const w of ["mars_portal_1", "mars_portal_1_com01"]) {
      const all = filesOf(join(SCRIPTS, w)).map((f) => f.text).join("\n");
      part.forEach((p, i) => {
        const n = i + 1;
        assert.ok(all.includes(`def scan_door${n}():\n    if pf_io_door${n}.used():\n        pf_io_door${n}._object.set_device_position(${p})`), `${w} door${n}`);
        assert.match(all, new RegExp(`\\.scan_door${n}\\(\\)[\\s\\S]*?\\.end_scan_door${n}\\(\\)[^\\n]*\n\\s+sleep\\(2\\)[^\\n]*\n\\s+\\w+\\.open_door${n}\\(\\)`), `${w} door${n}`);
      });
    }
  });
});
