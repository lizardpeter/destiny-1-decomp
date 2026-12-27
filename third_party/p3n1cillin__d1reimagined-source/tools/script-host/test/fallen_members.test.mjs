// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A named member the client never reports on (his squad has unnamed cells too, so no row of his own goes out) falls with his
// squad: is_alive() and alive_count() of him once the client has reported the squad alive and then at 0 for MEMBER_GONE_SECONDS.
// Sepiks Perfected stood at the refinery's captain for ever (strike_starfish phase02, 24 Dec). Needs D1_BUNDLES_DIR.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { types56578 } from "../src/types56578.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const bundlesFile = bundlesPathFor("strike_starfish");
const skip = bundlesFile && existsSync(bundlesFile) ? false : "D1_BUNDLES_DIR is not set to the content export folder holding strike_starfish.json";
const SQUAD = "sq_objective_fallen03c";

// phase02 with a party that shoots every squad 5 s after it stands. captain(w, s) says what the client reports of the
// captain's squad instead, if anything. Returns the world and when the Hive round (the step after his fall) was placed.
async function refinery(captain, seconds = 400) {
  const { World } = await import("./raid_client.mjs");
  // the strike as it is hosted: none of the row reports the raids have (their tally would tell of his death by itself)
  for (const k of ["SQUAD_GENERATION", "SQUAD_CELLS", "HOP_ONS", "OBJECT_STATES", "CARRIERS"]) delete process.env[`D1_AH_SCRIPTS_${k}`];
  const w = new World({ activity: "strike_starfish", file: bundlesFile, seed: 1 });
  const seen = new Map();
  let hive;
  await w.start(2);
  await w.run(seconds, (world) => {
    for (const s of world.squads.values()) {
      if (s.row.name === "sq_objective_hive01" && s.alive.length) hive ??= world.now / 10;
      if (s.row.name === SQUAD && captain) { captain(world, s); continue; }
      if (!s.alive.length) continue;
      if (!seen.has(s)) seen.set(s, world.now);
      else if (world.now - seen.get(s) >= 50) { world.kill(s, s.alive.length); seen.delete(s); }
    }
  }, (world) => hive !== undefined || world.errors.length > 0);
  assert.deepEqual(w.errors, []);
  return { w, hive };
}

// the captain's squad: up as placed, then what `steps` say ([seconds after it stood, a count or a whole message]), and nothing
// else. A message that is not the squad's is the captain's own (actor_state), or the host's (active_bundles).
const scripted = (steps, told) => {
  let stood;
  const left = [...steps];
  return (w, s) => {
    // the party's client says nothing of this squad by itself
    w.others ??= w.squadReport.bind(w);
    w.squadReport = (x) => { if (x.row.name !== SQUAD) w.others(x); };
    if (!s.alive.length && stood === undefined) return;
    stood ??= w.now;
    if (left.length && w.now - stood >= left[0][0] * 10) {
      const [, said] = left.shift();
      const message = typeof said === "number" ? { type: "squad_alive", count: said } : said;
      const row = message.type === "actor_state" ? w.row(2, `${SQUAD}__captain_major`) : s.row;
      w.report(row, message);
      told?.push([w.now / 10, message.count ?? message.type]);
    }
  };
};

describe("a named member who never reports falls with his squad", { skip }, () => {
  it("lets the refinery go on once the captain's squad is down (the hang of 24 Dec)", async () => {
    // as the hosted log has it: the count rises to 3, falls to 0, and nothing more is said of the squad or of him
    const { hive } = await refinery(scripted([[1, 1], [2, 3], [60, 1], [70, 0]]));
    assert.ok(hive !== undefined, "the Hive round is placed");
  });

  it("keeps him while the squad's count only dips to 0, and takes him 30 s after it stays there", async () => {
    const told = [];
    const { hive } = await refinery(scripted([[5, 3], [40, 0], [60, 1], [120, 0]], told));
    const last = told.at(-1)[0];
    assert.equal(told.length, 4, "no Hive round at the 20 s dip");
    assert.ok(hive >= last + 30 && hive < last + 40, `Hive at ${hive}, the last 0 at ${last}`);
  });

  it("takes a squad's state reports with no count for nothing", async () => {
    const state = (at, n) => [at, { type: "squad_state", state: n }];
    const { hive } = await refinery(scripted([state(1, 2), state(3, 3), state(5, 1)]));
    assert.equal(hive, undefined);
  });

  it("keeps him while the client's last word of him is that he is alive, before or after the 0", async () => {
    const alive = { type: "actor_state", generation: 1, cookie: 0, pc: 0, failed: false };
    for (const steps of [[[2, 3], [10, alive], [20, 0]], [[2, 3], [20, 0], [25, alive], [40, alive]]]) {
      const { hive } = await refinery(scripted(steps));
      assert.equal(hive, undefined, JSON.stringify(steps));
    }
  });

  it("counts only the time his area is active: 30 s from the return, unless a count above 0 comes", async () => {
    const { bundles } = readBundlesFile(bundlesFile);
    const all = bundles.map((b) => b.bundle >>> 0);
    const refineryBundle = bundles.find((b) => b.rows.some((r) => r.name === SQUAD)).bundle >>> 0;
    const away = { type: "active_bundles", bundles: all.filter((b) => b !== refineryBundle) };
    const back = { type: "active_bundles", bundles: all };
    for (const steps of [[[2, 3], [20, 0], [21, away], [81, back]], [[2, 3], [20, away], [21, 0], [81, back]]]) {
      const told = [];
      const { hive } = await refinery(scripted(steps, told), 450);
      const returned = told.at(-1)[0];
      assert.ok(hive >= returned + 30 && hive < returned + 40, `Hive at ${hive}, back at ${returned}`);
      const streamed = await refinery(scripted([...steps, [90, 3]]), 450);
      assert.equal(streamed.hive, undefined, "he is back within the 30 s");
    }
    const told = [];
    const { hive } = await refinery(scripted([[2, 3], [20, away], [40, back], [50, 0]], told), 450);
    const last = told.at(-1)[0];
    assert.ok(hive >= last + 30 && hive < last + 40, `Hive at ${hive}, the 0 at ${last}`);
  });

  it("forgets the time at 0 when the script places him again", async () => {
    const { w } = await refinery(scripted([[2, 3], [20, 0]]));
    const { bs, runtime } = w.sidecar.session;
    const captain = w.row(2, `${SQUAD}__captain_major`);
    const handle = [...runtime.objects].find((o) => o.row?.bundle === captain.bundle && o.row.typeIndex === captain.typeIndex && o.row.typeId === 2);
    assert.equal(bs.nativeRegistry.rowAnswer(handle, "is_alive", []), false, "gone with his squad");
    bs.nativeRegistry.rowAnswer(handle, "place", []);
    assert.equal(bs.nativeRegistry.rowAnswer(handle, "is_alive", []), undefined, "the new one is BullShcript's to answer for");
  });

  it("does not take him for silence, or for a 0 with no count above 0 since his placement", async () => {
    for (const steps of [[[5, 3]], [[5, 0]]]) {
      const { hive } = await refinery(scripted(steps), 300);
      assert.equal(hive, undefined, JSON.stringify(steps));
    }
  });
});

// What the client itself says of a named member, without a kill credited for him (the session is driven by the reports alone).
describe("a named member the client reports dead", { skip }, () => {
  const alive = { type: "actor_state", generation: 1, cookie: 0, pc: 0, failed: false };
  const dead = { ...alive, failed: true };
  // a squad of exactly `n` named members and no other bodies, with handles for it and them
  async function squadOf(n) {
    const { World } = await import("./raid_client.mjs");
    const w = new World({ activity: "strike_starfish", file: bundlesFile, seed: 1 });
    await w.start(2);
    w.squadReport = () => {}; // only what the case tells the session
    const { session } = w.sidecar;
    const { types, runtime, bs } = session;
    const template = [...runtime.objects].find((o) => o.writer && o.rows);
    for (const b of readBundlesFile(bundlesFile).bundles) {
      let squad, members = [];
      for (const r of [...b.rows, { typeId: types.Squad }]) {
        if (r.typeId === types.Actor) members.push(r);
        if (r.typeId !== types.Squad) continue;
        if (squad && members.length === n && squad.cells?.length === n && members.every((m) => m.name.startsWith(`${squad.name}__`))) {
          const bundle = b.bundle >>> 0;
          const handle = (row) => Object.create(template, { row: { value: { ...row, bundle } } });
          const tell = (row, message) => session.handle({ ...message, bundle, type_index: row.typeIndex });
          const handles = members.map(handle);
          const whole = handle(squad);
          return {
            session,
            bundle,
            wait: (seconds = 3) => w.run(seconds),
            respawnPlace: (i) => bs.nativeRegistry.rowAnswer(handles[i], "respawn", []),
            count: (c) => tell(squad, { type: "squad_alive", count: c }),
            says: (i, message) => tell(members[i], message),
            isAlive: (i) => bs.nativeRegistry.rowAnswer(handles[i], "is_alive", []),
            aliveCount: () => bs.nativeRegistry.rowAnswer(whole, "alive_count", []),
            place: (i) => bs.nativeRegistry.rowAnswer(handles[i], "place", []),
          };
        }
        squad = r;
        members = [];
      }
    }
    assert.fail(`no squad of ${n} named members`);
  }

  it("is dead at once when his squad is at 0, in either order of the two reports, and a late kill changes nothing", async () => {
    for (const memberFirst of [true, false]) {
      const s = await squadOf(1);
      s.count(1);
      s.says(0, alive);
      assert.equal(s.isAlive(0), undefined);
      if (memberFirst) s.says(0, dead);
      s.count(0);
      if (!memberFirst) s.says(0, dead);
      assert.equal(s.isAlive(0), undefined, "not before 2 s have passed");
      await s.wait();
      assert.equal(s.isAlive(0), false, `member first: ${memberFirst}`);
      assert.equal(s.aliveCount(), 0);
      s.session.handle({ type: "incident", id: 1825, name_hash: s.session.incidents.byId.get(1825).hash });
      s.says(0, dead);
      assert.equal(s.isAlive(0), false, "the kill that comes late");
    }
  });

  it("stays alive through a count of 0 while the client says nothing of his death, and stands again when placed", async () => {
    const s = await squadOf(1);
    s.count(1);
    s.says(0, alive);
    s.count(0);
    assert.equal(s.isAlive(0), undefined, "a dip");
    s.says(0, dead);
    s.count(0);
    await s.wait();
    assert.equal(s.isAlive(0), false);
    s.place(0);
    assert.equal(s.isAlive(0), undefined, "the new one");
  });

  it("says nothing of the other members of a squad of four", async () => {
    const s = await squadOf(4);
    s.count(4);
    for (let i = 0; i < 4; i++) s.says(i, alive);
    s.says(0, dead);
    s.count(3);
    await s.wait();
    assert.deepEqual([s.isAlive(1), s.aliveCount()], [undefined, undefined], "the squad is not at 0");
    s.count(0);
    assert.deepEqual([s.isAlive(1), s.aliveCount()], [undefined, undefined], "nobody said the second died");
    for (let i = 1; i < 4; i++) s.says(i, dead);
    s.count(0);
    await s.wait();
    assert.deepEqual([s.isAlive(0), s.isAlive(3), s.aliveCount()], [false, false, 0]);
  });

  it("does not take a death said in an area that is not active, or left within 2 s of it", async () => {
    for (const leftFirst of [true, false]) {
      const s = await squadOf(1);
      const away = () => s.session.handle({ type: "active_bundles", bundles: s.session.bundles.map((t) => t.bundle >>> 0).filter((b) => b !== s.bundle) });
      s.count(1);
      s.says(0, alive);
      if (leftFirst) away();
      s.says(0, dead);
      s.count(0);
      if (!leftFirst) away();
      await s.wait();
      assert.equal(s.isAlive(0), undefined, `left first: ${leftFirst}`);
    }
  });

  // A second wave: the others of his squad stand when he is placed, so his placement time stays where it was.
  it("gives a member placed beside standing others, who never reports, the full 30 s after their 0", async () => {
    const s = await squadOf(4);
    s.count(3);
    await s.wait(40);
    s.place(0);
    s.count(0);
    await s.wait(25);
    assert.equal(s.isAlive(0), undefined);
    await s.wait(7);
    assert.equal(s.isAlive(0), false);
  });

  it("is not switched off by a place() of a member who stands", async () => {
    for (const reported of [true, false]) {
      const s = await squadOf(1);
      s.count(1);
      if (reported) s.says(0, alive);
      await s.wait();
      s.place(0);
      if (reported) s.says(0, dead);
      s.count(0);
      await s.wait(reported ? 3 : 32);
      assert.equal(s.isAlive(0), false, `reported: ${reported}`);
    }
  });
});

// Every member some script waits on (wait_fall, is_alive, alive_count) has a squad row before his in his bundle, which is
// the squad BullShcript counts him with and the rule asks about.
describe("every member a script waits on", { skip }, () => {
  it("has a squad the rule finds", async () => {
    const types = types56578((await loadBullshcript()).api.ActivityBundleItemType);
    const folder = dirname(bundlesFile);
    const missing = [];
    let waits = 0;
    for (const world of readdirSync(SCRIPTS)) {
      const file = join(folder, `${world}.json`);
      const es = join(SCRIPTS, world, "es");
      if (!existsSync(file) || !existsSync(es)) continue;
      const squadded = new Set();
      for (const b of readBundlesFile(file).bundles) {
        let squad = false;
        for (const r of b.rows) {
          if (r.typeId === types.Squad) squad = true;
          else if (r.typeId === types.Actor && squad && r.name) squadded.add(r.name.slice(r.name.lastIndexOf(".") + 1));
        }
      }
      for (const entry of readdirSync(es, { recursive: true })) {
        if (!/\.es[pu]?$/.test(entry)) continue;
        const text = readFileSync(join(es, entry), "utf8");
        const members = new Set([...text.matchAll(/^squad_member (\w+)/gm)].map((m) => m[1]));
        for (const [, a, b] of text.matchAll(/wait_fall\((\w+)\)|(\w+)\.(?:is_alive|alive_count)\(\)/g)) {
          const name = a ?? b;
          if (!members.has(name)) continue;
          waits++;
          if (!squadded.has(name)) missing.push(`${world}/${entry}: ${name}`);
        }
      }
    }
    console.log(`# ${waits} waits on members`);
    assert.ok(waits > 50, `${waits} waits on members`);
    assert.deepEqual(missing, []);
  });
});
