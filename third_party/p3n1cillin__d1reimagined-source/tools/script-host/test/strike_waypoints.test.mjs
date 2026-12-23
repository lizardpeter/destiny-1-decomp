// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Strike and portal worlds: every objective whose bundle holds a <phase>.<objective>._nav_point row gets its waypoint when it is
// announced, and Dust Palace (mars_portal_1 and its com01 rework) announces its first objective without any trigger.
// The static check reads the committed scripts and the private content export (D1_BUNDLES_DIR); both tests skip without it.
// Offline: no emulator, no client. Nothing here says a waypoint draws in game.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const HERE = dirname(fileURLToPath(import.meta.url));
const SCRIPTS = resolve(HERE, "../../../ps4/scripts/56578");
const WORLD_RE = /strike|portal/;

const skip = (() => {
  if (!process.env.D1_BUNDLES_DIR) return "no content export (set D1_BUNDLES_DIR)";
  return false;
})();
if (skip) console.log(`# skipped: ${skip}`);

function files(dir) {
  const out = [];
  for (const e of readdirSync(dir, { withFileTypes: true })) {
    const p = join(dir, e.name);
    if (e.isDirectory()) out.push(...files(p));
    else out.push(p);
  }
  return out;
}

// objective instance name -> the unit class names that declare it ("<unit> <name>" lines), for classes that are objective units
function instances(world) {
  const dir = join(SCRIPTS, world, "es", world);
  const all = files(dir);
  const units = new Map();
  for (const f of all.filter((p) => p.endsWith(".esu"))) {
    const text = readFileSync(f, "utf8");
    if (!/^player_objective _player_objective\s*$/m.test(text)) continue;
    units.set(f.slice(f.lastIndexOf("/") + 1).replace(/^.*[\\/]/, "").replace(/\.esu$/, ""), { activates: /_player_objective\.nav_point_activate(_with_fallback)?\(/.test(text), declares: /^nav_point _nav_point\s*$/m.test(text) });
  }
  const out = new Map();
  for (const f of all.filter((p) => /\.esp?$/.test(p))) {
    for (const m of readFileSync(f, "utf8").matchAll(/^(\w+) (\w+)[ \t]*\r?$/gm)) {
      if (!units.has(m[1])) continue;
      if (!out.has(m[2])) out.set(m[2], []);
      out.get(m[2]).push({ unit: m[1], ...units.get(m[1]) });
    }
  }
  return out;
}

const worlds = readdirSync(SCRIPTS, { withFileTypes: true })
  .filter((d) => d.isDirectory() && WORLD_RE.test(d.name) && existsSync(join(SCRIPTS, d.name, "es", d.name)))
  .map((d) => d.name);

describe("strike worlds: an announced objective with a _nav_point row shows its waypoint", { skip }, () => {
  let checkedWorlds = 0;
  for (const world of worlds) {
    const path = bundlesPathFor(world, process.env);
    if (!path) continue;
    it(world, () => {
      const names = readBundlesFile(path).bundles.flatMap((b) => b.rows.map((r) => r.name).filter(Boolean));
      const rows = new Set(names);
      const objectives = names.filter((n) => n.endsWith("._player_objective")).map((n) => n.slice(0, -"._player_objective".length));
      const used = instances(world);
      let withNav = 0;
      const unwritten = [];
      for (const o of objectives) {
        const name = o.slice(o.indexOf(".") + 1);
        const decl = used.get(name);
        const hasNav = rows.has(`${o}._nav_point`);
        if (!decl) {
          if (hasNav) unwritten.push(o);
          continue;
        }
        if (hasNav) {
          withNav++;
          assert.ok(decl.every((d) => d.activates && d.declares), `${world}: ${o} has a _nav_point row but its unit (${decl.map((d) => d.unit)}) does not activate it`);
        } else {
          // a declared nav row that does not exist is a bind error
          assert.ok(decl.every((d) => !d.declares), `${world}: ${o} has no _nav_point row but its unit (${decl.map((d) => d.unit)}) declares one`);
        }
      }
      console.log(`# ${world}: objectives ${objectives.length} / with nav row and written ${withNav} / nav row, objective not written ${unwritten.length}`);
      checkedWorlds++;
      if (objectives.some((o) => rows.has(`${o}._nav_point`))) assert.ok(withNav + unwritten.length > 0);
    });
  }
  it("covers the strike and portal worlds", () => {
    assert.ok(worlds.length >= 18, `the folder holds the worlds (${worlds.length})`);
    assert.ok(checkedWorlds >= 18, `the export covers them (${checkedWorlds})`);
  });
});

const SECONDS = 120; // ours: how far the replay runs
const DUST_PALACE = ["mars_portal_1", "mars_portal_1_com01"];

describe("Dust Palace: the first objective is announced without any trigger", { skip }, () => {
  for (const world of DUST_PALACE) {
    it(world, async () => {
      const path = bundlesPathFor(world, process.env);
      assert.ok(path, `${world}: the export is there`);
      const bs = await loadBullshcript();
      const bundles = readBundlesFile(path);
      const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
      const session = await ActivitySession.create({
        activity: world,
        // no "trigger" kind: nothing arrives anywhere; the party is only ready
        assist: { kinds: new Set(["ready"]), seconds: 20 },
        bs,
        bundles,
        emit: () => undefined,
        incidents: IncidentTable.load(),
        phaseIndex: 0,
        scripts: synth.scripts,
      });
      const byKey = new Map();
      for (const tag of bundles.bundles) for (const r of tag.rows) if (r.name) byKey.set(`${tag.bundle}:${r.typeId}:${r.typeIndex}`, r.name);
      const messages = [];
      messages.push(...session.handle({ type: "start" }), ...session.handle({ key: "0", type: "player_spawned" }));
      for (let tick = 1; tick <= SECONDS * session.tickHz; tick++) messages.push(...session.handle({ now: tick, type: "tick" }));
      const shown = messages
        .filter((m) => m.type === "rows")
        .flatMap((m) => m.changes)
        .filter((c) => c.kind === "playerObjective" && c.state.state === 2)
        .map((c) => ({ name: byKey.get(`${c.item.bundle}:${c.item.typeId}:${c.item.typeIndex}`), nav: c.state.navPoints?.[0]?.ref }));
      const mine = shown.filter((s) => s.name === "phase00.pf_tv_entrance._player_objective" || s.name === "phase00.pf_tv_entrance");
      const first = mine.at(-1);
      assert.ok(first, `${world}: pf_tv_entrance is announced with no trigger fired (${shown.map((s) => s.name)})`);
      assert.ok(first.nav, `${world}: pf_tv_entrance shows its waypoint`);
      console.log(`# ${world}: pf_tv_entrance announced within ${SECONDS} script seconds with only the ready answer`);
    });
  }
});
