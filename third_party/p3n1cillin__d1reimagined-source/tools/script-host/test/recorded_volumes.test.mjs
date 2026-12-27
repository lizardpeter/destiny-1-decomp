// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every volume switch a recording of the original shows (ZONES: kill, damage and respawn zones) is in the script of the
// same world, bound to its volume, unless ZONE_LEFT_OUT says why not. The first half reads the scripts. The replay plays
// each world with the lab assist and sees each switch of ZONE_SITES go out with its volume; it needs the private content
// export (D1_BUNDLES_DIR) and a BullShcript checkout and skips without them. Offline: nothing here is seen in game.

import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { zoneReason, zonesOf } from "../tools/strike-gen/recorded.mjs";
import { ENTRANCES, ZONE_LEFT_OUT, ZONE_SITES, ZONES } from "../tools/strike-gen/recorded_data.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const VERB = { 1: "activate", 0: "deactivate" };
const escape = (s) => s.replace(/[.[\]]/g, "\\$&");

const filesOf = (dir) => readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
  (e.isDirectory() ? filesOf(join(dir, e.name)) : [join(dir, e.name)]));
const codeOf = (files) => files.map((f) => readFileSync(f, "utf8").replace(/\r/g, "").split("\n").map((l) => l.split("#")[0]).join("\n")).join("\n");

describe("recorded volume switches", () => {
  for (const world of Object.keys(ZONES)) {
    it(`${world} switches them, or says why not`, () => {
      // Prison of Elders has a folder of scripts for each of its levels
      for (const variant of readdirSync(join(SCRIPTS, world, "es")).filter((v) => v.startsWith(world))) {
        const code = codeOf(filesOf(join(SCRIPTS, world, "es", variant)).filter((f) => /\.es[up]?$/.test(f)));
        const missing = [];
        for (const [row, { volume, states }] of zonesOf(world)) {
          const leaf = row.split(".").at(-1);
          // the row is written whole (a prefab's) or without its phase
          const ref = `(?:${escape(row)}|${escape(row.slice(row.indexOf(".") + 1))})`;
          for (const state of states) {
            if (zoneReason(world, row, state)) continue;
            if (!new RegExp(`^trigger_group ${leaf} bind\\(${volume}\\)$`, "m").test(code)) missing.push(`${row}: not bound to ${volume}`);
            else if (!new RegExp(`^\\s+${ref}\\.${VERB[state]}\\(\\)`, "m").test(code)) missing.push(`${row}: no ${VERB[state]}()`);
          }
        }
        assert.deepEqual(missing, [], variant);
      }
    });
  }

  // A bound zone switches in the game in every activity, so none is switched on without a recording that has it on.
  it("switches on no bound zone a recording does not have on", () => {
    // Crota's lens bridge zone is ours (no recording of it); the Vault's kill_vault row has no name in the export the list uses
    const ours = ["moon_raid_1:to_bridge_gravity", "venus_raid_1:t_kill_vault"];
    const found = [];
    for (const world of readdirSync(SCRIPTS)) {
      const code = codeOf(filesOf(join(SCRIPTS, world)).filter((f) => /\.es[up]?$/.test(f)));
      const on = new Set([...zonesOf(world)].filter(([, r]) => r.states.includes("1")).map(([row]) => row.split(".").at(-1)));
      for (const [, group] of code.matchAll(/^trigger_group (\w+) bind\(/gm)) {
        if (!on.has(group) && new RegExp(`\\b${group}\\.activate\\(\\)`).test(code)) found.push(`${world}:${group}`);
      }
    }
    assert.deepEqual([...new Set(found)].sort(), ours);
  });

  it("leaves out only switches that were recorded", () => {
    for (const entry of Object.values(ZONE_LEFT_OUT).flatMap((list) => list.split(" "))) {
      const [world, row, state] = entry.split(":");
      assert.ok(zonesOf(world).get(row)?.states.includes(state), entry);
    }
  });

  it("writes only switches that were recorded and are not left out", () => {
    for (const [world, , , , on, off] of ZONE_SITES) {
      for (const [names, state] of [[on, "1"], [off, "0"]]) {
        for (const row of names.split(" ").filter(Boolean)) {
          assert.ok(zonesOf(world).get(row)?.states.includes(state), `${world}: ${row} was not switched ${state}`);
          assert.equal(zoneReason(world, row, state), undefined, `${world}: ${row} ${state}`);
        }
      }
    }
  });
});

// the switches (row, state, volume) a replay sends, the lab assist releasing the player-only waits, and its script errors
async function replayed(world, phaseIndex) {
  process.env.D1_AH_SCRIPTS_HOP_ONS = "1";
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const names = new Map(bundles.bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeId}:${r.typeIndex}`, r.name])));
  const name = (i) => names.get(`${i?.bundle >>> 0}:${i?.typeId}:${i?.typeIndex}`);
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["squad", "trigger", "interactable", "cinematic", "ready"]), seconds: 20 },
    bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex, scripts: synth.scripts,
  });
  const sent = new Set(), errors = new Set(session.loaded().compile_errors);
  let ended = false;
  const take = (list) => {
    for (const m of list) {
      ended ||= m.type === "ended";
      if (m.type === "log" && /thread \S+ failed|is not a row/.test(m.text)) errors.add(m.text);
      if (m.type !== "rows") continue;
      for (const { item, kind, state } of m.changes) {
        if (kind === "triggerGroup") sent.add(`${name(item)} ${state.state} ${name(state.volume)}`);
      }
    }
  };
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  const seconds = world.startsWith("ambient_") ? 60 : 7200;
  for (let tick = 1; tick <= seconds * session.tickHz && !ended; tick++) take(session.handle({ now: tick, type: "tick" }));
  return { sent, errors: [...errors] };
}

// where a replay starts: Prison of Elders does not get past its intro with a made-up party, so its two phases are started
const STARTS = { arena_champion: [1, 2] };

describe("recorded boss entrances", () => {
  it("gives each boss his recorded command after the step that puts him there", () => {
    for (const [world, file, script, after, member, sequence] of ENTRANCES) {
      const lines = readFileSync(join(SCRIPTS, world, "es", world, world, `${file}.es`), "utf8").split(/\r?\n/);
      const name = `cs_entrance_${member.slice(member.indexOf("__") + 2)}`;
      const declared = lines.indexOf(`command_script ${name}():`);
      assert.ok(declared >= 0, `${world}: ${name}`);
      assert.equal(lines[declared + 1], `    scripted_sequence("${sequence}")`, world);
      const start = lines.findIndex((l) => l.startsWith(`script ${script}():`));
      const at = lines.findIndex((l, i) => i > start && l.trim() === after);
      assert.ok(start >= 0 && at > start, `${world}: ${after}`);
      assert.equal(lines[at + 2], `    ${member}.execute(${name}())`, world);
    }
  });
});

describe("recorded volume switches, replayed", () => {
  for (const world of new Set(ZONE_SITES.map(([w]) => w))) {
    const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(world, process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
    if (skip) console.log(`# recorded_volumes ${world} replay skipped: ${skip}`);
    it(`${world} sends them with their volume`, { skip }, async () => {
      const runs = [];
      for (const phase of STARTS[world] ?? [0]) runs.push(await replayed(world, phase));
      const sent = new Set(runs.flatMap((r) => [...r.sent]));
      const errors = runs.flatMap((r) => r.errors);
      const asked = ZONE_SITES.filter(([w]) => w === world).flatMap(([, , , , on, off]) => [[on, 1], [off, 0]].flatMap(([list, state]) =>
        list.split(" ").filter(Boolean).map((row) => `${row} ${state} ${row.slice(0, row.lastIndexOf(".") + 1)}${zonesOf(world).get(row).volume}`)));
      assert.deepEqual(asked.filter((line) => !sent.has(line)), []);
      assert.deepEqual(errors, []);
    });
  }
});
