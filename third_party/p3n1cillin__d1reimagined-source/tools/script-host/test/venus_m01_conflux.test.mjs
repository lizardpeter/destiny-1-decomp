// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A Stranger's Call (act_venus_m01_engineering): each of the two sensor objectives waits for a player to use its terminal
// (an object, a filter and an interactable, as the conflux's), then the Ghost's scan runs 54 s and 40 s (the 56578 reference
// timing; that the scan follows the use is a stand-in), and the Vex block (the conflux) is done when a player uses its
// interactable, not when the marching squads die.
// Offline replay on the private content export (D1_BUNDLES_DIR); the replay skips without it, saying so. No emulator, no
// client, no player: nothing here says the conflux can be used in game.


import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const WORLD = "act_venus_m01_engineering";
const FOLDER = resolve(HERE, "../../../ps4/scripts/56578", WORLD);
const ES = join(FOLDER, "es", WORLD, WORLD);

const bundlesFile = bundlesPathFor(WORLD);
const skipReplay = bundlesFile && existsSync(bundlesFile) && findBullshcript() ? false : "no content export (set D1_BUNDLES_DIR) or no BullShcript checkout";
if (skipReplay) console.log(`# venus_m01 conflux replay skipped: ${skipReplay}`);

const text = (name) => readFileSync(join(ES, name), "utf8");

// One replay; assisted kinds name what the lab assist may release (the interactable is the player's use of the conflux).
async function replay(kinds, limitSeconds) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesFile);
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles);
  const session = await ActivitySession.create({
    activity: WORLD,
    assist: { kinds: new Set(kinds), seconds: 20 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    phaseIndex: 0,
    scripts: synth.scripts,
  });
  const messages = [];
  const take = (out) => messages.push(...out);
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  const phaseAt = [];
  let completeAt;
  for (let tick = 1; tick <= limitSeconds * session.tickHz; tick++) {
    const out = session.handle({ now: tick, type: "tick" });
    take(out);
    if (kinds.includes("squad")) {
      for (const m of out) for (const c of m.changes ?? []) {
        if (c.kind !== "squad" || !c.state?.bodies || c.state.placedAt === undefined) continue;
        const { bundle, typeIndex: type_index } = c.item;
        for (const count of [1, 0]) take(session.handle({ type: "squad_alive", bundle, type_index, count }));
      }
    }
    for (const m of out) if (m.type === "phase") phaseAt.push([m.name, Math.round(session.runtime.now)]);
    if (completeAt === undefined && out.some((m) => m.type === "activity_complete")) completeAt = session.runtime.now;
    if (messages.some((m) => m.type === "ended")) break;
  }
  return { bundles, completeAt, messages, phaseAt, session };
}

// The row name of an item in the export, "bundle:typeIndex" keyed.
function nameIndex(bundles) {
  const names = new Map();
  for (const b of bundles.bundles ?? bundles) for (const r of b.rows) names.set(`${b.bundle}:${r.typeIndex}`, r.name);
  return names;
}

describe("A Stranger's Call sensors and conflux follow the reference", () => {
  it("arms each sensor terminal, waits for its use, then scans 18 s and 11 s, and arms the conflux as a filter interaction", () => {
    const sensors = text(`${WORLD}_mission2.esp`).replace(/\r/g, "");
    const SENS = "bundle_22859cf8";
    assert.match(sensors, new RegExp(`pf_sensor01\\.announce\\(\\)\\n\\s+${SENS}\\.arm_sensor01\\(\\)\\n(?:\\s+#.*\\n)?\\s+sleep_until\\(${SENS}\\.sensor01_used\\(\\) or enc_entrance_m01\\.passed\\(\\)\\)\\n\\s+${SENS}\\.sensor01_disarm\\(\\)\\n\\s+${SENS}\\.sensor01_scan\\(\\)\\n\\s+sleep\\(18\\)`));
    assert.match(sensors, new RegExp(`pf_sensor02\\.announce\\(\\)\\n\\s+${SENS}\\.arm_sensor02\\(\\)\\n\\s+sleep_until\\(${SENS}\\.sensor02_used\\(\\) or enc_entrance_m01\\.passed\\(\\)\\)\\n\\s+${SENS}\\.sensor02_disarm\\(\\)\\n\\s+${SENS}\\.sensor02_scan\\(\\)\\n\\s+sleep\\(11\\)`));
    assert.match(sensors, /whether the player must stay for the scan is not observed/, "what is not observed is said in the phase header");
    const sensEnc = text(`${SENS}.es`);
    assert.ok(sensEnc.split(/\r?\n/).includes("@activity_bundle(0x22859cf8)"), "the sensors' bundle is declared by its group id");
    for (const n of ["pf_sensor01", "pf_sensor02"]) assert.ok(sensEnc.includes(`${WORLD}_interact ${n}`), `${n} is an interact member`);
    const block = text(`${WORLD}_mission4.esp`).replace(/\r/g, "");
    assert.match(block, /sleep_until\(enc_entrance_m01\.block_used\(\)\)\n\s+enc_entrance_m01\.block_disarm\(\)\n(?:\s+print\(.*\)\n)+\s+pf_vex_block\.finish\(\)/);
    assert.ok(!block.includes("march_cleared"), "the marching squads no longer end the block");
    const enc = text("enc_entrance_m01.es");
    assert.match(enc, /act_venus_m01_engineering_interact pf_vex_block/);
    const klass = readFileSync(join(FOLDER, "es", WORLD, `${WORLD}_interact.esu`), "utf8");
    assert.ok(!klass.includes("enable_all_players"), "the filter form, not enable_all_players");
    assert.ok(klass.includes("add_players_with_activity_flag"));
  });

  describe("replay on the content export", { skip: skipReplay }, () => {
    it("with the player's use of the conflux it runs through kill, resist and the outro", async () => {
      const { completeAt, phaseAt } = await replay(["squad", "trigger", "interactable", "cinematic", "ready"], 3600);
      console.log(`# venus_m01 assisted: ${phaseAt.map(([n, t]) => `${n} ${t}`).join(", ")}; activity_complete at ${Math.round(completeAt)} s`);
      const names = phaseAt.map(([n]) => n);
      assert.deepEqual(names.slice(-3), ["phase_entrance_vex_conflux", "phase_entrance_resist_vex", "phase_engineering_outro"]);
      assert.ok(completeAt !== undefined, "activity_complete");
      const at = Object.fromEntries(phaseAt);
      assert.ok(at.phase_entrance_goto - at.phase_shattered_coast_sensors >= 54 + 40, "both sensor waits are served");
    });

    it("places no Vex squad during the scan of the conflux, and places them after use, with defence starting alongside resist", async () => {
      const { bundles, messages } = await replay(["squad", "trigger", "interactable", "cinematic", "ready"], 3600);
      const names = nameIndex(bundles);
      const nameOf = (item) => names.get(`${item.bundle}:${item.typeIndex}`);
      const VEX = /^sq_(?!dummies$)/;
      // The ordered events: objective states, and squads placed (bodies in the world).
      const events = [];
      for (const m of messages) {
        if (m.type !== "rows") continue;
        for (const c of m.changes) {
          const n = nameOf(c.item ?? {});
          if (!n) continue;
          if (c.kind === "playerObjective") events.push({ n: n.replace(/\._player_objective$/, "").replace(/^[^.]*\./, ""), state: c.state.state });
          if (c.kind === "squad" && c.state?.placedAt !== undefined && c.state.bodies > 0) events.push({ squad: n });
        }
      }
      const at = (f) => events.findIndex(f);
      const scan = at((e) => e.n === "pf_vex_block");
      const used = at((e) => e.n === "pf_vex_block" && e.state === 3);
      const resist = at((e) => e.n === "pf_resist_vex");
      assert.ok(scan >= 0 && resist > scan, "the scan objective is announced, then resist the Vex");
      const placed = events.map((e, i) => [e, i]).filter(([e]) => e.squad && VEX.test(e.squad));
      assert.ok(placed.length > 0, "the Vex squads are placed in the replay");
      assert.ok(used > scan);
      for (const [e, i] of placed) assert.ok(i > used, `${e.squad} waits for the scan`);
      assert.ok(at((e) => e.squad === "sq_march01") < resist);
      for (const want of ["sq_march01", "sq_mid_snipers", "sq_def_center01"]) assert.ok(placed.some(([e]) => e.squad === want), `${want} is placed`);
    });

    it("creates the conflux's model before the scan is armed", async () => {
      const { bundles, messages } = await replay(["squad", "trigger", "interactable", "cinematic", "ready"], 3600);
      const names = nameIndex(bundles);
      const objects = [];
      for (const m of messages) {
        if (m.type !== "rows") continue;
        for (const c of m.changes) if (c.kind === "object" && c.state?.present) objects.push(names.get(`${c.item.bundle}:${c.item.typeIndex}`));
      }
      const model = objects.indexOf("o_vex_block_network_a");
      const prompt = objects.indexOf("pf_vex_block._object");
      assert.ok(model >= 0, "the conflux's model object is created");
      assert.ok(prompt >= 0 && model < prompt, "the model is created before the interact object is armed");
    });

    it("places the Vex waves one after the other, each once the one before is dead", async () => {
      const placedFirst = (bundles, messages) => {
        const names = nameIndex(bundles);
        const first = new Map();
        for (const m of messages) {
          if (m.type !== "rows") continue;
          for (const c of m.changes) {
            if (c.kind !== "squad" || c.state?.placedAt === undefined || !(c.state.bodies > 0)) continue;
            const n = names.get(`${c.item.bundle}:${c.item.typeIndex}`);
            if (!first.has(n)) first.set(n, c.state.placedAt);
          }
        }
        return first;
      };
      // Synthetic client reports: each wave is placed strictly after the one before.
      const assisted = await replay(["squad", "trigger", "interactable", "cinematic", "ready"], 3600);
      const at = placedFirst(assisted.bundles, assisted.messages);
      const order = ["sq_march01", "sq_march02", "sq_march03", "sq_mid_snipers", "sq_def_center01", "sq_left_ledge_sniper", "sq_def_anchor01"];
      for (const n of order) assert.ok(at.has(n), `${n} is placed`);
      for (let i = 1; i < order.length; i++) assert.ok(at.get(order[i]) > at.get(order[i - 1]), `${order[i]} is placed after ${order[i - 1]}`);
    });

    it("without a use of the terminals the mission stops at the first sensor", async () => {
      const { completeAt, messages, phaseAt } = await replay(["squad", "trigger", "cinematic", "ready"], 1800);
      const names = phaseAt.map(([n]) => n);
      assert.ok(names.includes("phase_shattered_coast_sensors"), "the sensors phase began");
      assert.ok(!names.includes("phase_entrance_goto"), "the sensors do not complete on a timer");
      assert.equal(completeAt, undefined, "no activity_complete");
      assert.ok(!messages.some((m) => m.type === "ended"));
    });

    it("the sensors phase advances only with the player's use of the terminals, and the scan follows each use", async () => {
      // 900 s is far past the old 54 s + 40 s timer: without the use nothing moves.
      const held = await replay(["squad", "trigger", "cinematic", "ready"], 900);
      assert.ok(held.phaseAt.some(([n]) => n === "phase_shattered_coast_sensors"));
      assert.ok(!held.phaseAt.some(([n]) => n === "phase_entrance_goto"), "no use, no advance");
      const used = await replay(["interactable", "trigger", "cinematic", "ready"], 900);
      const at = Object.fromEntries(used.phaseAt);
      assert.ok(at.phase_entrance_goto !== undefined, "with the use the phase advances");
      // the assist's release is not instant (20 s), and each scan follows its use: both scans are served after it
      assert.ok(at.phase_entrance_goto - at.phase_shattered_coast_sensors >= 54 + 40, "both scans are served after the uses");
    });

    it("both sensor terminals bind to rows of the sensors' bundle, the same pair of rows as the conflux's", async () => {
      const bundles = readBundlesFile(bundlesFile);
      const list = bundles.bundles ?? bundles;
      const byGroup = (id) => list.find((b) => (b.bundle >>> 0) === id);
      const sensors = byGroup(0x22859cf8);
      const entrance = byGroup(0x288128f1);
      assert.ok(sensors && entrance, "both bundles are in the export");
      const row = (b, name) => b.rows.find((r) => r.name === name);
      const block = { object: row(entrance, "pf_vex_block._object"), filter: row(entrance, "pf_vex_block._object_filter") };
      assert.ok(block.object && block.filter, "the conflux pair exists");
      for (const n of ["pf_sensor01", "pf_sensor02"]) {
        const object = row(sensors, `${n}._object`);
        const filter = row(sensors, `${n}._object_filter`);
        assert.ok(object, `${n}._object is a row`);
        assert.ok(filter, `${n}._object_filter is a row`);
        assert.equal(object.typeId, block.object.typeId, "the object row has the conflux object's row type");
        assert.equal(filter.typeId, block.filter.typeId, "the filter row has the conflux filter's row type");
        assert.ok(object.importIdent, `${n}._object has the import identifier its flag binds to`);
      }
    });
  });
});

// Direct client inputs from slice 64. No assist. Observe ticks at the message boundary,
// so an early carry cannot hide behind a later phase transition.
async function entrance(phaseIndex = 3) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesFile);
  const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles);
  const s = await ActivitySession.create({
    activity: WORLD, phaseIndex, bs, bundles, scripts, emit: () => undefined, incidents: IncidentTable.load(),
  });
  assert.deepEqual(s.loaded().compile_errors, []);
  const names = nameIndex(bundles);
  const rows = new Map();
  for (const b of bundles.bundles) for (const r of b.rows) rows.set(r.name, { bundle: b.bundle, type_index: r.typeIndex, ident: r.importIdent });
  const logs = [], placed = [], objectives = [], phases = [];
  const hz = s.tickHz;
  let tick = 0, complete = false;
  function send(input) {
    for (const m of s.handle(input)) {
      if (m.type === "error") assert.fail(m.text);
      if (m.type === "log") {
        assert.doesNotMatch(m.text, /thread \S+ failed|is not a row/);
        if (m.text.includes("venus:")) logs.push({ tick, text: m.text });
      }
      if (m.type === "phase") phases.push(m.name);
      if (m.type === "activity_complete") complete = true;
      if (m.type !== "rows") continue;
      for (const { item, kind, state } of m.changes) {
        const name = names.get(`${item?.bundle}:${item?.typeIndex}`);
        if (kind === "squad" && state?.placedAt !== undefined && state.bodies > 0) placed.push({ tick, name });
        if (kind === "playerObjective") objectives.push({ tick, name, state: state.state });
      }
    }
  }
  const step = () => send({ type: "tick", now: ++tick });
  const run = (seconds) => { for (let i = 0; i < seconds * hz; i++) step(); };
  const until = (predicate, seconds = 90) => {
    const end = tick + seconds * hz;
    while (!predicate() && tick < end) step();
    assert.ok(predicate(), `${predicate} at ${tick}: ${JSON.stringify(logs.slice(-5))} ${JSON.stringify(placed.slice(-4))}`);
  };
  const lines = (str) => logs.filter((l) => l.text.includes(str));
  const placedAt = (name) => placed.filter((p) => p.name === name).at(-1)?.tick;
  const report = (name, count) => send({ type: "squad_alive", ...rows.get(name), count });
  function use() {
    until(() => lines("waiting for pf_vex_block interaction").length > lines("released pf_vex_block by interaction").length);
    send({ type: "interaction", names: [rows.get("pf_vex_block._object").ident] });
    const last = placedAt("sq_march01");
    until(() => placedAt("sq_march01") !== last);
  }
  send({ type: "active_bundles", bundles: bundles.slices.find((b) => b.slice_set === 64).bundles });
  send({ type: "start" });
  send({ type: "player_spawned", key: "0" });
  return { hz, lines, logs, placed, placedAt, phases, objectives, report, run, step, until, use,
    wipe: () => send({ type: "hard_wipe" }),
    finish() {
      until(() => phases.includes("phase_engineering_outro"));
      run(2);
      send({ type: "cinematic_finished", ...rows.get("phase_engineering_outro.pf_113_str._cinematic") });
      until(() => complete);
    } };
}

const marches = ["sq_march01", "sq_march02", "sq_march03"];
const middle = ["sq_mid_snipers", "sq_mid_goblins", "sq_anchor", "sq_center01"];
const defence = [["sq_def_center01", "sq_def_center02", "sq_right_ledge_sniper"], ["sq_left_ledge_sniper"], ["sq_def_anchor01", "sq_def_anchor02"]];
const carry = (n) => `the client never reported ${n} alive within 60 s of placing it, carrying on`;

function fall(r, group) {
  r.until(() => group.every((n) => r.placedAt(n) !== undefined));
  for (const n of group) r.report(n, 1);
  r.run(1);
  for (const n of group) r.report(n, 0);
}

describe("Venus entrance without assist", { skip: skipReplay }, () => {
  it("carries each silent marcher at its own 60 s, then advances through the middle", async () => {
    const r = await entrance();
    r.use();
    for (const n of marches) {
      r.until(() => r.lines(carry(n)).length > 0);
      assert.deepEqual(r.lines(carry(n)).map((l) => l.tick - r.placedAt(n)), [60 * r.hz], n);
    }
    fall(r, middle);
    r.until(() => r.phases.includes("phase_entrance_resist_vex"));
  });

  it("carries an initial zero only at 60 s, without counting a fall", async () => {
    const r = await entrance();
    r.use();
    const n = marches[0];
    r.report(n, 0);
    r.run(60);
    assert.deepEqual(r.lines(carry(n)).map((l) => l.tick - r.placedAt(n)), [60 * r.hz]);
    assert.equal(r.lines("reported only zero").length, 1);
    assert.equal(r.lines("released by count").length, 0);
  });

  it("holds a living squad for 400 s and restarts the full hold on a one-tick rise", async () => {
    const r = await entrance();
    r.use();
    const n = marches[0];
    r.report(n, 1);
    r.run(400);
    assert.equal(r.lines(carry(n)).length, 0);
    assert.equal(r.placedAt(marches[1]), undefined);
    r.report(n, 0);
    r.run(3);
    r.report(n, 1);
    r.step();
    r.report(n, 0);
    r.run(3);
    assert.equal(r.lines("released by count").length, 0);
    r.step();
    assert.equal(r.lines("sq_march01 released by count at 0 for 3 s").length, 1);
    r.until(() => r.placedAt(marches[1]));
  });

  it("counts concurrent allowances independently, holds the standing squad and accepts late reports", async () => {
    const r = await entrance(4);
    const [a, b, c] = defence[0];
    r.until(() => r.placedAt(a));
    r.report(a, 1);
    r.report(b, 0);
    r.run(60);
    for (const n of [b, c]) assert.deepEqual(r.lines(carry(n)).map((l) => l.tick - r.placedAt(n)), [60 * r.hz]);
    r.report(c, 1);
    r.report(a, 0);
    r.run(10);
    assert.equal(r.placedAt(defence[1][0]), undefined);
    assert.equal(r.lines(carry(c)).length, 1);
    r.report(c, 0);
    r.until(() => r.placedAt(defence[1][0]));
  });

  it("does not complete either objective on silence alone, then accepts a late defence fall", async () => {
    const r = await entrance();
    r.use();
    r.run(500);
    assert.equal(r.lines("carrying on").length, 13);
    assert.equal(r.lines("waiting for a confirmed defence fall").length, 1);
    assert.ok(!r.objectives.some((o) => /pf_(kill|resist)_vex/.test(o.name) && o.state === 3));
    assert.ok(!r.phases.includes("phase_engineering_outro"));
    fall(r, [defence[0][0]]);
    r.finish();
    assert.equal(r.lines("carrying on").length, 13);
  });

  it("starts a fresh allowance after a hard wipe nine seconds from placement", async () => {
    const r = await entrance();
    r.use();
    r.run(9);
    r.wipe();
    r.use();
    const n = marches[0];
    r.run(70);
    assert.deepEqual(r.lines(carry(n)).map((l) => l.tick - r.placedAt(n)), [60 * r.hz]);
  });

  it("also restarts both silent and previously living defence waits on a wipe", async () => {
    const r = await entrance(4);
    const [n] = defence[0];
    r.until(() => r.placedAt(n));
    r.report(n, 1);
    r.run(9);
    r.wipe();
    r.until(() => r.lines("waiting right").length === 2);
    r.run(61);
    for (const name of defence[0]) {
      assert.deepEqual(r.lines(carry(name)).map((l) => l.tick - r.placedAt(name)), [60 * r.hz]);
    }
  });

  it("cancels the old allowance on a hard wipe with no re-placement", async () => {
    const r = await entrance();
    r.use();
    r.run(9);
    r.wipe();
    r.run(100);
    assert.equal(r.lines("carrying on").length, 0);
    assert.equal(r.lines("waiting march1").length, 1);
    assert.equal(r.lines("waiting for pf_vex_block interaction").length, 2);
  });

  it("ignores a standing cloud, completes both objectives after defence and plays the closing line", async () => {
    const r = await entrance();
    r.use();
    for (const n of marches) fall(r, [n]);
    r.until(() => r.placedAt("sq_cloud02"));
    r.report("sq_cloud02", 1);
    fall(r, middle);
    for (const group of defence) fall(r, group);
    r.finish();
    assert.equal(r.lines("middle released with sq_cloud02 still standing").length, 1);
    assert.equal(r.lines("anchors released with sq_cloud02 still standing").length, 1);
    assert.deepEqual(r.placed.filter((p) => p.name.includes("cloud")).map((p) => p.name).sort(),
      ["sq_cloud01", "sq_cloud02", "sq_cloud03", "sq_cloud04", "sq_cloud05", "sq_left_ledge_cloud", "sq_right_ledge_cloud"]);
    assert.equal(r.lines("released md_vn01_020_60 done").length, 1);
    assert.equal(r.lines("released md_vn01_020_70 done").length, 1);
    assert.equal(r.lines("carrying on").length, 0);
    assert.equal(r.lines("released md_vn01_020_100 done").length, 1);
    const right = r.placedAt(defence[0][0]);
    const closing = r.lines("waiting md_vn01_020_100")[0].tick;
    const cleared = r.lines("released entrance by confirmed defence fall")[0].tick;
    assert.ok(r.objectives.some((o) => o.name.includes("pf_kill_vex") && o.state === 2 && o.tick < right));
    assert.ok(r.objectives.some((o) => o.name.includes("pf_resist_vex") && o.state === 1 && o.tick === right));
    for (const name of ["pf_kill_vex", "pf_resist_vex"]) {
      // one entry per state: the waypoint calls resend the row
      const changes = r.objectives.filter((o) => o.name.includes(name)).filter((o, i, all) => o.state !== all[i - 1]?.state);
      assert.ok(changes.some((o) => o.state === 2 && o.tick < r.placedAt("sq_def_anchor01")), JSON.stringify(changes));
      assert.deepEqual(changes.map((o) => o.state), [1, 2, 3, 0], "incoming, active, complete, clear");
      assert.ok(changes[2].tick >= cleared && changes[2].tick < closing, JSON.stringify(changes));
    }
  });
});
