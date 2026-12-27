// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// recorded_temperaments.tsv against every world's scripts and content rows, and one replay with the knob on. Offline, not in-game.

import assert from "node:assert/strict";
import { existsSync, readFileSync, readdirSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { DEFAULT_KINDS } from "../tools/replay-generated.mjs";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { NamedMembers } from "../src/named_members.mjs";
import { recordedRows, recordedTempers, recordedTempersEnv, withRecorded } from "../src/recorded_temperaments.mjs";
import { ScriptSet } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const rows = recordedRows();
const worlds = [...new Set(rows.map((r) => r.world))];
const skipCompile = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const fnv1 = (s) => [...s].reduce((h, c) => (Math.imul(h, 0x01000193) ^ c.charCodeAt(0)) >>> 0, 0x811c9dc5);
// freeze, despawn, no fire, no attack: they need their end, which a table at the placing cannot give
const HOLD = ["temper_freeze", "temper_despawn", "temper_combat_no_fire", "temper_combat_no_attack"].map(fnv1);

// A squad's or a receiver's own name: without indexes, the last dotted part.
const base = (name) => name.replace(/\[[^\]]*\]/g, "").split(".").at(-1);
const CALL = /((?:\w+(?:\[[^\]]*\])?\.)*\w+(?:\[[^\]]*\])?)\.(?:de)?activate_temperament\(\s*([^)]*)\)/g;

// What a world's scripts switch: `squad hash` for a declared squad ("*" for a name in a variable), and through any other receiver
// the hashes alone (`via`), or with a name in a variable the whole world.
function switched(text) {
  const declared = new Set([...text.matchAll(/^\s*(?:squad|static_array<\s*squad\s*,[^>]*>)\s+([\w.]+)/gm)].map((m) => base(m[1])));
  const out = { lit: new Set(), via: new Set(), whole: false };
  for (const [, who, arg] of text.matchAll(CALL)) {
    const name = /^(["'])(.*)\1$/.exec(arg.trim())?.[2];
    const hash = name === undefined ? "*" : name.startsWith("0x") ? Number(name) >>> 0 : fnv1(name);
    if (declared.has(base(who))) out.lit.add(`${base(who)} ${hash}`);
    else if (name === undefined) out.whole = true;
    else out.via.add(hash);
  }
  return out;
}

describe("recorded temperaments", () => {
  it("is off unless D1_SCRIPTS_RECORDED_TEMPERS=1", () => {
    assert.equal(recordedTempersEnv({}), false);
    assert.equal(recordedTempersEnv({ D1_SCRIPTS_RECORDED_TEMPERS: "1" }), true);
  });

  it("goes on a placed squad beside its script's own, six at most, and on nothing else", () => {
    const of = new Map([["7:3", [10, 20]]]);
    const change = (state) => ({ kind: "squad", item: { bundle: 7, typeIndex: 3 }, state });
    for (const unplaced of [change({ bodies: 0 }), change({ temperaments: [] })]) assert.equal(withRecorded(unplaced, of), unplaced);
    assert.deepEqual(withRecorded(change({ bodies: 2, temperaments: [20] }), of).state.temperaments, [20, 10]);
    assert.deepEqual(withRecorded(change({ roster: [1], temperaments: [1, 2, 3, 4, 5] }), of).state.temperaments, [1, 2, 3, 4, 5, 10]);
  });

  it("has no row for a temperament a script of the world switches on or off for that squad, and none that needs its end", () => {
    for (const world of worlds) {
      assert.ok(existsSync(join(SCRIPTS, world)), `${world} has scripts`);
      const text = readdirSync(join(SCRIPTS, world), { recursive: true }).map(String)
        .filter((f) => /\.(es|esu|esp)$/.test(f)).map((f) => readFileSync(join(SCRIPTS, world, f), "utf8")).join("\n");
      const { lit, via, whole } = switched(text);
      assert.ok(!whole, `${world} passes a temperament name in a variable: no rows for it`);
      for (const r of rows.filter((x) => x.world === world)) {
        const hash = Number.parseInt(r.temperament, 16);
        assert.ok(!lit.has(`${base(r.squad)} ${hash}`) && !lit.has(`${base(r.squad)} *`) && !via.has(hash), `${world} ${r.squad} ${r.temperament} is the script's`);
        assert.ok(!HOLD.includes(hash), `${world} ${r.squad} ${r.temperament} holds or removes the squad`);
        assert.ok(Number(r.n) >= 1 && r.n === r.m, `${world} ${r.squad}: on every recorded placing`);
      }
    }
  });

  it("counts an indexed or dotted receiver as its squad, and a variable as any squad", () => {
    const got = switched(`squad sq_a\nstatic_array<squad, 2> sq_b\n  pf.sq_a.activate_temperament("0x1")\n  sq_b[i + 1].deactivate_temperament("0x2")\n  leader.activate_temperament("0x3")`);
    assert.deepEqual([[...got.lit], [...got.via], got.whole], [["sq_a 1", "sq_b 2"], [3], false]);
    assert.equal(switched("sq.activate_temperament(name)").whole, true);
  });

  it("is on a squad placed only through its member, which is said to be placed after the script's own change", () => {
    const named = new NamedMembers([{ bundle: 7, rows: [{ typeId: 1, typeIndex: 0, name: "sq_a" }, { typeId: 2, typeIndex: 1, name: "sq_a__x" }] }], { Squad: 1, Actor: 2 });
    const session = Object.assign(Object.create(ActivitySession.prototype), {
      allDead: false, changes: [{ item: { bundle: 7, typeIndex: 1 }, kind: "actor", state: { placed: true } }, { item: { bundle: 7, typeIndex: 0 }, kind: "squad", state: { bodies: 0 } }],
      endedSent: false, hardWipeArmed: false, letGo: [], namedMembers: named, out: [], runtime: { now: 0 }, tempers: new Map([["7:0", [10]]]),
    });
    session.collect();
    const squad = session.out[0].changes.find((c) => c.kind === "squad");
    assert.equal(squad.state.placedAt, 1);
    assert.deepEqual(squad.state.temperaments, [10]);
  });

  const missing = worlds.filter((w) => !bundlesPathFor(w));
  it("binds every row of every world to a squad of its content rows", { skip: missing.length > 0 && "D1_BUNDLES_DIR is not set to the content export folder" }, () => {
    for (const world of worlds) {
      const squads = new Set(readBundlesFile(bundlesPathFor(world)).bundles.flatMap((b) =>
        b.rows.filter((r) => r.typeId === 1).map((r) => `${b.bundle >>> 0}:${r.typeIndex}:${r.name}`)));
      for (const r of rows.filter((x) => x.world === world)) {
        assert.ok(squads.has(`${Number.parseInt(r.bundle, 16)}:${r.type_index}:${r.squad}`), `${world} ${r.squad} (${r.bundle}/${r.type_index})`);
      }
    }
  });

  const WORLD = "venus_portal_1";
  it("with the knob on, a replay differs only by the recorded temperaments", { skip: skipCompile || (!bundlesPathFor(WORLD) && `no content export for ${WORLD}`) }, async () => {
    const bs = await loadBullshcript();
    const run = async (recordedTempers) => {
      const session = await ActivitySession.create({
        activity: WORLD, bs, recordedTempers, seed: 1, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0,
        assist: { seconds: 10, kinds: new Set(DEFAULT_KINDS.split(",")) },
        bundles: readBundlesFile(bundlesPathFor(WORLD)), scripts: ScriptSet.fromDir(bs.api, join(SCRIPTS, WORLD)),
      });
      const out = [...session.handle({ type: "start" }), ...session.handle({ key: "0", type: "player_spawned" })];
      for (let t = 1; t <= 1200 * session.tickHz; t++) out.push(...session.handle({ now: t, type: "tick" }));
      return out.filter((m) => m.type === "rows").flatMap((m) => m.changes);
    };
    const [off, on] = [await run(false), await run(true)];
    const of = recordedTempers(WORLD);
    assert.ok(on.some((c, i) => c.kind === "squad" && JSON.stringify(c) !== JSON.stringify(off[i])), "a recorded temperament goes out");
    assert.equal(JSON.stringify(on), JSON.stringify(off.map((c) => (c.kind === "squad" ? withRecorded(c, of) : c))));
  });
});
