// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Chamber of Night (activity 180, act_moon_m5_strength, build 56578): the whole mission offline, driven by ONLY the messages the activity
// host really sends (player_spawned, the player triggers, the cinematic's end, squad_alive, the button's interaction) and no lab assist.
//   - script text: the phases and their annotations, the objective bindings, the open values labelled, no file of the private
//     reconstruction copied (these need nothing private);
//   - replay (needs the content export, D1_BUNDLES_DIR; skips with the reason without it): with D1_SCRIPTS_KILLS_FROM_ALIVE on (the
//     session option), squad_alive drops credit the wizards' kills and the mission reaches activity_complete; with it off the mission
//     stalls at the kill objective, because the activity host never sends a kill.
// Offline: nothing here says the mission works in game.

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const SCRIPTS = resolve(HERE, "../../../ps4/scripts/56578");
const W = "act_moon_m5_strength";
const esDir = join(SCRIPTS, W, "es", W, W);
const read = (f) => readFileSync(join(esDir, f), "utf8");

describe("Chamber of Night script text", () => {
  it("annotates the two chamber phases with @hard_wipe and no other", () => {
    const wiped = [];
    for (let i = 1; i <= 8; i++) if (/^@hard_wipe\(\)$/m.test(read(`${W}_mission${i}.esp`))) wiped.push(i);
    assert.deepEqual(wiped, [6, 7]);
  });
  it("binds the kill objective to the wizards' identifier and counts their number", () => {
    const t = read(`${W}_mission7.esp`);
    assert.match(t, /pf_objective_kill\.bind_kill\("0x[0-9A-F]{8}", 3\)/);
    assert.match(t, /tg_moon_m5_climax_so\.activate\(\)/);
    assert.match(t, /tg_moon_m5_climax_so\.deactivate\(\)/);
  });
  it("binds the button's object, flag and listener, and the placement, to one identifier", () => {
    const t = read(`${W}_mission8.esp`);
    const ids = [...t.matchAll(/bind_button\("(0x[0-9A-F]{8})"\)/g)].map((m) => m[1]);
    assert.equal(ids.length, 2);
    assert.equal(ids[0], ids[1]);
    const c = readFileSync(join(SCRIPTS, W, "es", W, `${W}_button_nav.esu`), "utf8");
    for (const v of ["_object.import_only_bind_object(identifier)", "_activity_flag.import_only_bind(identifier)", "_incident_listener.import_only_bind(identifier)"]) assert.ok(c.includes(v), v);
    assert.ok(!read(`${W}_mission8.esp`).includes("sleep(3)"), "the old 3 s stand-in is gone");
  });
  it("keeps the first objective on a game condition, not the capture's 82 s clock", () => {
    const t = read(`${W}_mission1.esp`);
    assert.ok(!t.includes("sleep(82)"));
    assert.match(t, /sleep_until_timeout\(bundle_f385d0ca\.hellmouth_lines_done\(\), \d+\)/);
  });
  it("labels every capture pause an open value", () => {
    for (const f of ["bundle_d53aaa20.es", "bundle_f385d0ca.es", `${W}_mission8.esp`]) {
      for (const l of read(f).split("\n")) {
        if (/^\s*sleep\(\d/.test(l)) assert.match(l, /# open value/, `${f}: ${l.trim()}`);
      }
    }
  });
  it("asks the client's report for every wave wait, carries on only a squad never reported alive, retasks the second wave by the clock and never carries on the ogre", () => {
    const t = read("bundle_d53aaa20.es");
    assert.ok(!/sleep_until_timeout\(sq\.alive_count\(\) == 0, cap\)/.test(t), "no capped wait on the count is left");
    assert.match(t, /def wave_fell\(sq\):\s+return sq\.was_reported_alive\(\) and \(sq\.alive_count\(\) == 0 or sq\.count_at_firing_area\(\) == 0\)/);
    for (const sq of ["sq_knights_a", "sq_troopers_a", "sq_knights_b", "sq_troopers_b"]) {
      assert.match(t, new RegExp(`gen_${sq} == mine and waited < 180 and not ${sq}\\.was_reported_alive\\(\\)`));
      assert.match(t, new RegExp(`int gen_${sq} = 0`));
      assert.match(t, new RegExp(`never_${sq} and not ${sq}\\.was_reported_alive\\(\\)`));
      assert.match(t, new RegExp(`dead_${sq} = sleep_until_dead_${sq}\\(\\)`));
    }
    assert.ok(t.indexOf("sq_troopers_b.set_task(") < t.indexOf("dead_sq_knights_b = sleep_until_dead_sq_knights_b"), "the retask comes before the wait");
    assert.match(t, /sleep_until_boss_dead\(sq_minibosses\)/);
    const boss = t.slice(t.indexOf("def sleep_until_boss_dead"), t.indexOf("# The four gates"));
    assert.match(boss, /while not sq\.was_reported_alive\(\):/);
    assert.ok(!/sleep_until_timeout\(sq\.alive_count\(\) == 0/.test(boss), "the boss's fall is not capped");
    assert.match(read(`${W}_mission7.esp`), /sleep_until\(pf_objective_kill\.is_complete\(\) or bundle_d53aaa20\.wizards_down\(\)\)/);
  });
  it("takes the ogre as fallen only after its count held at 0, and logs what released each wait of the last fight", () => {
    const t = read("bundle_d53aaa20.es");
    const boss = t.slice(t.indexOf("def sleep_until_boss_dead"), t.indexOf("# The four gates"));
    assert.match(boss, /sleep_until_timeout\(sq\.alive_count\(\) > 0, 3\)/);
    assert.match(boss, /if sq\.alive_count\(\) == 0:\s+break/);
    assert.match(t, /\(count at 0 for 3 s\)/);
    const m = read(`${W}_mission7.esp`);
    for (const l of ["released by the kill objective", "released by the wizards down", "waiting for the first wave", "the last fight wait released"]) assert.ok(m.includes(l), l);
    for (const sq of ["sq_troopers_a", "sq_knights_b", "sq_troopers_b"]) {
      assert.match(t, new RegExp(`${sq} released by its count at 0`));
      assert.match(t, new RegExp(`${sq} released by credited kills`));
      assert.match(t, new RegExp(`the client never reported ${sq} alive within 180 s of placing it, carrying on`));
    }
  });
  it("opens each gate the waves use at a step of the chamber script", () => {
    const t = read("bundle_d53aaa20.es");
    for (const g of ["rush", "intro", "selection", "swords"]) assert.match(t, new RegExp(`o_gate_${g}\\.set_device_position\\(1\\)`));
    assert.match(t, /o_gate_intro\.set_device_position\(0\)/);
    assert.match(t, /sleep_until\(ritual_started\)\s+open_rush_gate\(\)/);
    assert.match(read("enc_strength_m5.es"), /sq_cave_ledge\.held_down\(3\) and sq_cave_floor\.held_down\(3\), 180/);
    assert.match(t, /sq_troopers_c\.kill\(\)/);
  });
});

const bundlesPath = bundlesPathFor(W, process.env);
const RITUAL_ID = 0xd53aaa20;
const skip = bundlesPath ? false : "no content export (set D1_BUNDLES_DIR)";
if (skip) console.log(`# skipped: ${skip}`);

// Runs the mission with only the messages the activity host sends. Returns { done, phase, phases, waiting }.
async function play({ kills, maxSeconds, silent = [], unseen = [], zeroOnly = [], flicker = [], wipe, holdOgre = false, flickerOgre = false }) {
  let flickerEnd = 0;
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPath);
  const list = bundles.bundles ?? bundles;
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
  const session = await ActivitySession.create({
    activity: W, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), killsFromAlive: kills, phaseIndex: 0, scripts: synth.scripts,
  });
  const rowOf = (name, bundle) => {
    for (const b of list) for (const r of b.rows) if (r.name === name && (bundle === undefined || b.bundle === bundle)) return { bundle: b.bundle, type_index: r.typeIndex, importIdent: r.importIdent };
    throw new Error(`no row ${name}`);
  };
  const buttonIdent = list.flatMap((b) => b.rows).find((r) => r.name === "phase_strength_complete.pf_objective_button_a._object").importIdent;
  const phases = new Map();
  let phase = "", done = false, t = 0, wipedAt = -1;
  const logs = [];
  const placed = [];
  const silentKeys = new Set(silent.map((n) => { const r = rowOf(n, RITUAL_ID); return `${r.bundle}:${r.type_index}`; }));
  const keysOf = (names) => new Set(names.map((n) => { const r = rowOf(n, RITUAL_ID); return `${r.bundle}:${r.type_index}`; }));
  const unseenKeys = keysOf(unseen); // never reported at all
  const zeroKeys = keysOf(zeroOnly); // reported 0 right after placement and never above 0
  const flickerKeys = keysOf(flicker); // reported alive, 0 for 1 s, alive again, then 0 for good
  const ogre = rowOf("sq_minibosses", RITUAL_ID);
  const ogreKey = `${ogre.bundle}:${ogre.type_index}`;
  // wipe: { name, after, then }: a hard wipe `after` s after the squad `name` was first placed; then = "normal" (the client reports as before),
  // "unseen" (the squad is never reported again) or "halt" (the client sends no squad report at all, so nothing is placed again)
  let wiped = false, halted = false;
  const wipeKey = wipe ? keysOf([wipe.name]).values().next().value : undefined;
  const placeTimes = new Map(); // squad key -> [t of each placement]
  const pending = new Map(); // squad key -> { bundle, type_index, n, at, stage }
  const scan = (msgs) => {
    for (const m of msgs) {
      if (m.type === "phase") { phase = m.name; phases.set(m.name, t); }
      if (m.type === "activity_complete") done = true;
      if (m.type === "log" && typeof m.text === "string" && /chamber:|^sq_/.test(m.text)) logs.push(`${t.toFixed(1)} ${m.text}`);
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind === "squad" && c.state?.placedAt !== undefined && c.state.bodies > 0) {
          const k = `${c.item.bundle}:${c.item.typeIndex}`;
          const p = pending.get(k);
          if (!p) placed.push(k);
          if (!p || p.placedAt !== c.state.placedAt) placeTimes.set(k, [...(placeTimes.get(k) ?? []), t]);
          if (!p || p.placedAt !== c.state.placedAt) pending.set(k, { bundle: c.item.bundle, type_index: c.item.typeIndex, n: c.state.bodies, placedAt: c.state.placedAt, at: t, stage: 0, killedByScript: c.state.killed !== undefined });
          else if (c.state.killed !== undefined) p.killedByScript = true;
        }
      }
    }
  };
  const send = (m) => scan(session.handle(m));
  send({ type: "start" });
  send({ key: "0", type: "player_spawned" });
  const once = new Set();
  const trig = (name) => { if (!once.has(name)) { once.add(name); send({ type: "trigger", ...rowOf(name) }); } };
  const hz = session.tickHz;
  const phaseAge = () => t - (phases.get(phase) ?? 0);
  for (let i = 1; i <= maxSeconds * hz && !done; i++) {
    t = i / hz;
    send({ now: i, type: "tick" });
    if (phaseAge() > 30 && phase === "phase_2_hellmouth" && !once.has("cracks")) { once.add("cracks"); for (const n of [0, 1]) send({ type: "interaction", names: [rowOf(`obj_m5_multi_placement._objects[${n}]`).importIdent] }); }
    if (phaseAge() > 8) {
      if (phase === "phase_goto_launchtubes") trig("phase_goto_launchtubes.pf_objective_goto._player_trigger");
      if (phase === "phase_3_launchtubes") trig("phase_3_launchtubes.pf_obj_cine_trigger._player_trigger");
      if (phase === "phase_goto_strength") trig("phase_goto_strength.pf_objective_goto._player_trigger");
      if (phase === "phase_strength_start") { trig("pt_gate"); trig("phase_strength_start.pf_obj_ritual_trigger._player_trigger"); }
    }
    if (phase === "phase_cinematic" && phaseAge() > 6 && !once.has("cine")) { once.add("cine"); send({ type: "cinematic_finished", ...rowOf("phase_cinematic.pf_cine_110a_mrt._cinematic") }); }
    // the enemy-status reports: a placed squad is seen with its members, then all of them gone in one report
    if (wipe && !wiped && placeTimes.has(wipeKey) && t - placeTimes.get(wipeKey)[0] >= wipe.after) {
      wiped = true;
      wipedAt = t;
      send({ type: "hard_wipe" });
      pending.clear();
      if (wipe.then === "unseen") unseenKeys.add(wipeKey);
      if (wipe.then === "halt") halted = true;
    }
    if (halted) continue;
    for (const p of pending.values()) {
      const pk = `${p.bundle}:${p.type_index}`;
      if (p.stage === 0 && t - p.at > 3 && unseenKeys.has(pk)) continue;
      if (p.stage === 0 && t - p.at > 3 && zeroKeys.has(pk)) { p.stage = 2; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); continue; }
      if (p.stage === 0 && t - p.at > 3) { p.stage = 1; send({ type: "squad_alive", bundle: p.bundle, count: p.n, type_index: p.type_index }); }
      else if (p.stage === 1 && t - p.at > 14 && !p.killedByScript) {
        const key = `${p.bundle}:${p.type_index}`;
        if (silentKeys.has(key) || (holdOgre && key === ogreKey)) continue;
        if ((flickerOgre && key === ogreKey) || flickerKeys.has(key)) {
          // the count reads 0, then above 0 one second later, then 0 for good: the first 0 is not a death
          p.stage = 3; p.flickerAt = t; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); continue;
        }
        p.stage = 2; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); }
      else if (p.stage === 3 && t - p.flickerAt >= 1) { p.stage = 4; send({ type: "squad_alive", bundle: p.bundle, count: p.n, type_index: p.type_index }); }
      else if (p.stage === 4 && t - p.flickerAt >= 2) { p.stage = 2; flickerEnd = t; send({ type: "squad_alive", bundle: p.bundle, count: 0, type_index: p.type_index }); }
    }
    if (phase === "phase_strength_complete" && phaseAge() > 5 && !once.has("button")) { once.add("button"); send({ type: "interaction", names: [buttonIdent] }); }
  }
  const waiting = session.runtime.debugSnapshot().threads.filter((x) => x.state !== "dead").map((x) => String(x.waitingOn));
  return { done, phase, flickerEnd, wipedAt, placeTimes, phases: [...phases.keys()], waiting, logs, placed, key: (n) => { const r = rowOf(n, RITUAL_ID); return `${r.bundle}:${r.type_index}`; } };
}

describe("Chamber of Night, played with only the messages the activity host sends", { skip }, () => {
  it("with kills derived from squad_alive it runs every phase to activity_complete", async () => {
    const r = await play({ kills: true, maxSeconds: 3000 });
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    assert.equal(r.phases.length, 8);
    assert.equal(r.phases[7], "phase_strength_complete");
  });
  it("with no kill incident at all the wizards leaving the count still starts the waves and the mission completes", async () => {
    const r = await play({ kills: false, maxSeconds: 3000 });
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    assert.ok(r.placed.includes(r.key("sq_thrall_exploders_a1")), "the first wave was placed");
    assert.ok(r.logs.some((l) => /the wizards were seen standing and are gone/.test(l)), r.logs.join(" | "));
  });
  it("carries on a wave squad the client never reports alive after 180 s, with the line, and still reaches the ogre wave", async () => {
    for (const mode of ["unseen", "zeroOnly"]) {
      const r = await play({ kills: true, maxSeconds: 3000, [mode]: ["sq_knights_b", "sq_troopers_b"] });
      assert.ok(r.done, `${mode}: stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
      for (const n of ["sq_minibosses", "sq_thrall_miniboss", "sq_troopers_c"]) assert.ok(r.placed.includes(r.key(n)), `${mode}: ${n} was placed`);
      const all = r.logs.join("\n");
      for (const sq of ["sq_knights_b", "sq_troopers_b"]) {
        const line = r.logs.find((l) => l.includes(`the client never reported ${sq} alive within 180 s of placing it, carrying on`));
        assert.ok(line, `${mode}: ${all}`);
        assert.ok(!all.includes(`${sq} released by its count at 0`) && !all.includes(`${sq} released by credited kills`), `${mode}: ${sq} was not a fall`);
      }
    }
  });
  it("carries on the first wave's troopers only on the never-reported rule", async () => {
    const r = await play({ kills: true, maxSeconds: 3000, zeroOnly: ["sq_troopers_a"] });
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    const line = r.logs.find((l) => l.includes("the client never reported sq_troopers_a alive within 180 s of placing it, carrying on"));
    assert.ok(line);
    const placedAt = r.placeTimes.get(r.key("sq_troopers_a"))[0]; // its wait starts only after the knights' own
    assert.ok(parseFloat(line) - placedAt >= 170, `${placedAt} -> ${line}`);
    assert.ok(!r.logs.some((l) => /sq_troopers_a released by/.test(l)));
  });
  it("waits for ever on a wave squad the client reported alive and never drops, with no release for 400 s", async () => {
    const r = await play({ kills: true, maxSeconds: 3000, silent: ["sq_knights_b"] });
    assert.ok(!r.done, "the mission must not complete while sq_knights_b stands");
    assert.equal(r.phase, "phase_4_strength");
    const all = r.logs.join("\n");
    assert.ok(!/sq_knights_b released by/.test(all) && !/never reported sq_knights_b/.test(all), all);
    assert.ok(r.waiting.some((w) => /sq_knights_b|was_reported_alive|alive_count|count_at_firing_area/.test(w)), r.waiting.join(" | "));
    const start = parseFloat(r.logs.find((l) => /waiting for sq_knights_b to be reported alive/.test(l)));
    assert.ok(3000 - start > 400, "the wait outlasted 400 s");
  });
  it("releases a wave squad spawned in stages only after its last 0 held for 3 s", async () => {
    const r = await play({ kills: false, maxSeconds: 3000, flicker: ["sq_knights_b"] });
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    const rel = r.logs.find((l) => /sq_knights_b released by its count at 0/.test(l));
    assert.ok(rel, r.logs.join("\n"));
    assert.ok(parseFloat(rel) >= r.flickerEnd + 3 - 0.01, `released at ${rel}, flicker ended ${r.flickerEnd}`);
  });
  it("does not release the ogre wait on a one-tick count flicker, and says so in the log", async () => {
    const r = await play({ kills: true, maxSeconds: 3000, flickerOgre: true });
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    const all = r.logs.join("\n");
    assert.match(all, /count read above 0 again, still waiting/);
    const fell = r.logs.find((l) => /\(the ogre\) has fallen/.test(l));
    assert.ok(fell, all);
    assert.ok(parseFloat(fell) >= r.flickerEnd + 3 - 0.01, `released at ${fell}, flicker ended ${r.flickerEnd}`);
  });
  it("names what released each wait of the last fight in the script log", async () => {
    const r = await play({ kills: true, maxSeconds: 3000, unseen: ["sq_knights_b"] });
    assert.ok(r.done);
    const all = r.logs.join("\n");
    for (const re of [/waiting for the wizards/, /released by the (kill objective|wizards down)/, /waiting for sq_troopers_a to be reported alive/, /sq_troopers_a released by (its count at 0|credited kills)/, /the client never reported sq_knights_b alive/, /the last fight wait released/]) assert.match(all, re);
  });
  it("never carries on an ogre the client does not report: 400 s of waiting, a script line every 60 s, no release", async () => {
    const r = await play({ kills: true, maxSeconds: 1500, unseen: ["sq_minibosses"] });
    assert.ok(!r.done);
    assert.equal(r.phase, "phase_4_strength");
    assert.ok(r.placed.includes(r.key("sq_minibosses")));
    const lines = r.logs.filter((l) => /\(the ogre\) has not been reported alive yet/.test(l));
    assert.ok(lines.length >= 7, `${lines.length} lines in 1500 s`);
    assert.ok(parseFloat(lines.at(-1)) - parseFloat(lines[0]) >= 400, "the wait outlasted 400 s");
    assert.ok(!r.logs.some((l) => /never reported sq_minibosses|\(the ogre\) has fallen/.test(l)));
  });
  // The 180 s is counted from THIS placement: a hard wipe in the strength phase does not stop the watcher thread of a wave squad.
  const carryLines = (r, sq) => r.logs.filter((l) => l.includes(`the client never reported ${sq} alive within 180 s of placing it, carrying on`));
  for (const [what, then] of [["never reported", "unseen"], ["reported alive before the wipe, silent after it", "unseen"]]) {
    it(`after a hard wipe 9 s into a wave squad's placement (${what}), carries on 180 s after the re-placement (never earlier), once`, async () => {
      const r = await play({ kills: true, maxSeconds: 3000, wipe: { name: "sq_troopers_a", after: 9, then }, ...(what === "never reported" ? { unseen: ["sq_troopers_a"] } : {}) });
      assert.ok(r.wiped !== false && r.wipedAt > 0, "the wipe was sent");
      const times = r.placeTimes.get(r.key("sq_troopers_a"));
      assert.ok(times.length >= 2, `placed again after the wipe: ${times}`);
      const second = times.at(-1);
      const lines = carryLines(r, "sq_troopers_a");
      assert.equal(lines.length, 1, r.logs.join("\n"));
      const gap = parseFloat(lines[0]) - second;
      assert.ok(gap >= 179.9 && gap <= 185, `carried on (never earlier than 180 s; the script clock polls on ticks, so a few seconds late at most) ${gap} s after the re-placement (placed at ${second}, wiped at ${r.wipedAt})`);
      assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
    });
  }
  it("after a hard wipe with no re-placement, no carry-on line is written for the unplaced wave squad", async () => {
    const r = await play({ kills: true, maxSeconds: 600, wipe: { name: "sq_troopers_a", after: 9, then: "halt" } });
    assert.ok(r.wipedAt > 0);
    assert.equal(r.placeTimes.get(r.key("sq_troopers_a")).length, 1, "not placed again");
    assert.equal(r.logs.filter((l) => /the client never reported/.test(l)).length, 0, r.logs.join("\n"));
    assert.ok(600 - r.wipedAt > 300);
  });
  it("after a hard wipe the re-placed wave squad is reported alive again: no carry-on, the mission completes", async () => {
    const r = await play({ kills: true, maxSeconds: 3000, wipe: { name: "sq_troopers_a", after: 9, then: "normal" } });
    assert.ok(r.wipedAt > 0);
    assert.ok(r.placeTimes.get(r.key("sq_troopers_a")).length >= 2);
    assert.equal(r.logs.filter((l) => /the client never reported/.test(l)).length, 0, r.logs.join("\n"));
    assert.ok(r.done, `stopped in ${r.phase}; waiting on ${r.waiting.join(" | ")}`);
  });
  it("completes only after the ogre squad is reported dead", async () => {
    const held = await play({ kills: true, maxSeconds: 3000, holdOgre: true });
    assert.ok(!held.done, "the mission must not complete while the ogre is reported alive");
    assert.equal(held.phase, "phase_4_strength");
    assert.ok(held.placed.includes(held.key("sq_minibosses")));
    assert.ok(held.waiting.some((w) => /sq_minibosses|alive_count/.test(w)), held.waiting.join(" | "));
    assert.ok(!held.logs.some((l) => /\(the ogre\) has fallen/.test(l)));
  });
});
