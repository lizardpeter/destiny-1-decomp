// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The objects tools/strike-gen/objects.mjs places for a step: every one in every world is an object row of its bundle, made
// once, by the phase it belongs to; and a step about destroyable ones ends on their reports or on its fights. Needs the private
// content export (D1_BUNDLES_DIR). Offline: nothing here says they appear, or report a destroyed one, in game.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { FAMILY, LEFT_OUT, SITES, expand } from "../tools/strike-gen/objects.mjs";
import { RECORDED } from "../tools/strike-gen/recorded_data.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const worlds = [...new Set(SITES.map((s) => s.world))];
const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)"
  : worlds.some((w) => !bundlesPathFor(w, process.env)) ? "no content export (set D1_BUNDLES_DIR)" : false;
if (skip) console.log(`# area_objects skipped: ${skip}`);

const read = (path) => readFileSync(path, "utf8").replace(/\r\n/g, "\n");
const folder = (world) => join(SCRIPTS, world, "es", world);

// "bundle:row" of every row a world's encounter scripts declare, class members under their instance's name
async function declared(world) {
  const bs = await loadBullshcript();
  const scripts = ScriptSet.fromDir(bs.api, join(SCRIPTS, world));
  const classes = new Map(scripts.files.map((f) => [scripts.schemaOf(f.path)?.name, f.path]));
  const out = new Set();
  const walk = (path, bundle, prefix) => {
    for (const m of scripts.schemaOf(path)?.members ?? []) {
      const array = /^static_array<\s*(\w+)\s*,\s*(\d+)\s*>$/.exec(m.type);
      for (let i = 0; i < (array ? Number(array[2]) : 1); i++) {
        const name = `${prefix}${m.name}${array ? `[${i}]` : ""}`;
        const cls = classes.get(array ? array[1] : m.type);
        if (cls) walk(cls, bundle, `${name}.`);
        else out.add(`${bundle}:${name}`);
      }
    }
  };
  for (const f of scripts.files) {
    const id = scripts.schemaOf(f.path)?.activityBundleName;
    if (id !== undefined) walk(f.path, id >>> 0, "");
  }
  return out;
}

async function open(world, phaseIndex, kinds) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world, assist: { kinds: new Set(kinds), seconds: 5 }, bs, bundles, emit: () => undefined,
    incidents: IncidentTable.load(), phaseIndex, scripts: synth.scripts,
  });
  const changes = [];
  let tick = 0;
  const take = (out) => changes.push(...out.filter((m) => m.type === "rows").flatMap((m) => m.changes));
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  const run = (seconds) => {
    for (const end = tick + seconds * session.tickHz; tick < end;) take(session.handle({ now: ++tick, type: "tick" }));
  };
  return { bs, bundles, session, changes, take, run };
}

describe("objects placed for a step", { skip }, () => {
  it("are object rows of their bundle, made once, by their own phase", () => {
    let total = 0;
    for (const world of worlds) {
      assert.equal(RECORDED[world], undefined, `${world} has a recording: its objects are recorded.mjs's`);
      const content = JSON.parse(readFileSync(bundlesPathFor(world, process.env), "utf8"));
      const dir = join(folder(world), world);
      const files = readdirSync(dir).map((f) => [f, read(join(dir, f))]);
      const root = read(join(folder(world), `${world}.es`));
      const missions = [...root.matchAll(/^(\w+) \w+$/gm)].map((m) => m[1]).filter((m) => /_mission\d+$/.test(m));
      for (const site of SITES.filter((s) => s.world === world)) {
        const encounter = read(join(dir, `${site.enc}.es`));
        const name = /^@activity_bundle\((?:"(\w+)"|(0x[0-9a-fA-F]+))\)/m.exec(encounter);
        const id = name[2] ? Number(name[2]) : [...Buffer.from(name[1])].reduce((h, c) => (Math.imul(h, 0x01000193) ^ c) >>> 0, 0x811c9dc5);
        const rows = new Map(content.bundles.find((b) => b.bundle >>> 0 === id >>> 0).rows.map((r) => [r.name, r.typeId]));
        for (const row of site.rows.flatMap((p) => expand(rows, p))) {
          const made = encounter.split("\n").filter((l) => l.trim() === `${row}.create()`);
          assert.equal(made.length, 1, `${world}: ${row} is made once`);
          total += 1;
        }
        const calls = files.filter(([, text]) => text.includes(`${site.enc}.place_area_${site.phase}()`));
        assert.deepEqual(calls.map(([f]) => f), [`${missions[site.phase - 1]}.esp`], `${world}: phase ${site.phase} places them`);
      }
    }
    console.log(`# area_objects: ${total} objects in ${worlds.length} worlds`);
  });

  it("account for every hazard and destroyable row of every scripted world without a recording", async () => {
    const missing = [];
    let walked = 0;
    for (const world of readdirSync(SCRIPTS)) {
      const file = bundlesPathFor(world, process.env);
      if (RECORDED[world] || !file || !existsSync(join(folder(world), `${world}.es`)) || !existsSync(join(folder(world), world))) continue;
      walked += 1;
      const { bundles } = JSON.parse(readFileSync(file, "utf8"));
      const made = await declared(world);
      const dir = join(folder(world), world);
      const code = [...readdirSync(folder(world)), ...readdirSync(dir).map((f) => join(world, f))]
        .filter((f) => /\.es[pu]?$/.test(f)).map((f) => read(join(folder(world), f)).replace(/#.*$/gm, "")).join("\n");
      // a script makes the row, or the instance or array it is in: create(), place(), a console's arm(), or a loop over it
      const created = (name) => {
        const esc = (s) => s.replace(/[.[\]]/g, "\\$&");
        const base = name.split(/[.[]/)[0];
        return new RegExp(`(^|[^\\w.])${esc(name)}\\.(create|place|arm)\\(`, "m").test(code)
          || new RegExp(`(^|[^\\w.])${base}(\\.(create|place|arm)\\(|:$)|\\bin ${base}:`, "m").test(code);
      };
      // the bundles the scripts name; the world's others are patrol and public content
      const own = new Set([...made].map((k) => Number(k.slice(0, k.indexOf(":")))));
      for (const b of bundles.filter((x) => own.has(x.bundle >>> 0))) {
        for (const { name } of b.rows.filter((r) => r.typeId === 4 && FAMILY.test(r.name))) {
          const key = `${b.bundle >>> 0}:${name}`;
          const left = (LEFT_OUT[world] ?? []).some(([re]) => re.test(name));
          const covered = made.has(key) && created(name);
          if (!covered && !left) missing.push(`${world}: ${key}`);
          assert.ok(!(covered && left), `${world}: ${key} is both created and left out`);
        }
      }
    }
    assert.ok(walked > 5, `${walked} worlds walked`);
    console.log(`# area_objects: ${walked} scripted worlds without a recording walked`);
    assert.deepEqual(missing, []);
  });

  it("are made as their phase starts", async () => {
    for (const site of SITES.filter((s) => !s.after)) {
      const { session, changes, run } = await open(site.world, site.phase - 1, ["ready"]);
      run(3);
      const made = changes.filter((c) => c.kind === "object");
      const rows = new Map(readBundlesFile(bundlesPathFor(site.world, process.env)).bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeIndex}:${r.typeId}`, r.name])));
      const names = new Set(made.map((c) => rows.get(`${c.item.bundle >>> 0}:${c.item.typeIndex}:${c.item.typeId}`)));
      for (const p of site.rows) assert.ok([...names].some((n) => n?.startsWith(p.split("[]")[0])), `${site.world} phase ${site.phase}: ${p}`);
      assert.deepEqual(session.loaded().compile_errors, []);
    }
  });
});

// The Wretched Eye's "destroy SIVA nodes": the step is over when the next objective (pobj_gotomidboss) is shown.
describe("the SIVA nodes step", { skip }, () => {
  const world = "strike_oath";
  const bunker = 0xf71dac2a;
  async function start(kinds) {
    const s = await open(world, 1, kinds);
    const content = JSON.parse(readFileSync(bundlesPathFor(world, process.env), "utf8"));
    const nodes = content.bundles.find((b) => b.bundle >>> 0 === bunker).rows.filter((r) => /^nanite_colony_[abc]\[/.test(r.name) && r.typeId === 4);
    assert.equal(nodes.length, 9);
    const next = content.bundles.flatMap((b) => b.rows.map((r) => [b.bundle >>> 0, r])).find(([, r]) => r.name === "phase_hubbunker.pobj_gotomidboss");
    const ended = () => s.changes.some((c) => c.item.bundle >>> 0 === next[0] && c.item.typeId === next[1].typeId && c.item.typeIndex === next[1].typeIndex);
    const report = (list) => {
      for (const r of list) s.take(s.session.handle({ type: "object_alive", bundle: bunker, type_id: 4, type_index: r.typeIndex, alive: false }));
    };
    return { ...s, nodes, ended, report };
  }

  it("ends when all nine are reported destroyed, not on eight", async () => {
    const s = await start(["ready", "trigger"]);
    s.run(3);
    s.report(s.nodes.slice(0, 8));
    s.run(30);
    assert.equal(s.ended(), false, "one node stands and the fights are not over");
    s.report(s.nodes.slice(8));
    s.run(3);
    assert.equal(s.ended(), true);
  });

  it("ends by its fights when no node is ever reported", async () => {
    const s = await start(["ready", "trigger", "squad"]);
    s.run(600);
    assert.equal(s.ended(), true);
  });

  it("makes the nodes again after a wipe", async () => {
    const s = await start(["ready", "trigger"]);
    s.run(3);
    s.changes.length = 0;
    s.take(s.session.handle({ type: "hard_wipe" }));
    s.run(3);
    const again = new Set(s.changes.filter((c) => c.kind === "object" && c.item.bundle >>> 0 === bunker).map((c) => c.item.typeIndex));
    for (const r of s.nodes) assert.ok(again.has(r.typeIndex), r.name);
    assert.equal(s.ended(), false);
  });
});
