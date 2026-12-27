// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every wait on an ordinary squad ends once the fight is idle, in every world's scripts (carry.mjs): a stuck or unreachable enemy
// must not hold a mission for ever. Bosses, tanks and named mini-bosses are never released. Text only: no export, no BullShcript.
import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { test } from "node:test";
import { fileURLToPath } from "node:url";
import { EXEMPT_WORLDS, NAMED_TARGETS, NO_IDLE_WORLDS, PURE_WAITS, bossName, loneSquad } from "../tools/strike-gen/carry.mjs";

const SCRIPTS = fileURLToPath(new URL("../../../ps4/scripts/56578", import.meta.url));
const scripts = readdirSync(SCRIPTS, { recursive: true }).map(String).filter((f) => /\.(es|esu|esp)$/.test(f))
  .map((f) => ({ f, world: f.split(/[\\/]/)[0], text: readFileSync(join(SCRIPTS, f), "utf8").replace(/\r\n/g, "\n") }));

test("every ordinary squad wait of every world has the idle release, and no boss has it", () => {
  const missing = [], wrong = [];
  let released = 0;
  for (const { f, world, text } of scripts) {
    if (NO_IDLE_WORLDS.has(world)) continue;
    for (const m of text.matchAll(/^ +(?:held = )?cw_\d+\.observe\([\w.[\]]+, "([^"]+)", (?:true|false|last_fight), "([^"]*)"\)/gm)) {
      const [, label, why] = m;
      const held = /^a (named )?boss/.test(why) || bossName(label.replace(/^\w+\./, "")) || NAMED_TARGETS[world]?.includes(label) || PURE_WAITS[world]?.includes(label);
      const has = text.includes(`.give_up(${JSON.stringify(label)}, `);
      if (!held && !has) missing.push(`${f}: ${label}`);
      if (held && has) wrong.push(`${f}: ${label}`);
      released += has;
    }
  }
  assert.deepEqual(missing, []);
  assert.deepEqual(wrong, [], "a boss, tank or named mini-boss is released");
  assert.ok(released > 3000, `found ${released}`);
});

// quest_paper's mission 5 has no wait instances at all (its one list wait is a plain count): left out, not covered
const NO_SHARED_WAIT = ["quest_paper/es/quest_paper/quest_paper/quest_paper_mission5.esp"];

// A squad of one member reported alive is never let go by idle time, in any step of any world: give_up()'s third argument says so for a
// wait that lets go, and the fight's own idle release asks lone_up() first.
const noExport = !process.env.D1_BUNDLES_DIR && "D1_BUNDLES_DIR is not set to the content export folder";
test("no idle release anywhere lets go a one-member squad seen alive", { skip: noExport }, () => {
  const wrong = [];
  let held = 0;
  for (const { f, world, text } of scripts) {
    for (const m of text.matchAll(/cw_\d+\.give_up\("([^"]+)", [\w.[\]]+, (\w+)\)/g)) {
      if (!loneSquad(world, m[1].replace(/\[\d+\]$/, ""))) continue;
      held++;
      if (m[2] !== "true") wrong.push(`${f}: ${m[1]}`);
    }
    if (text.includes("def fight_idle(") && !text.includes("    if lone_up(squads, groups):\n        return false\n")) wrong.push(`${f}: fight_idle`);
  }
  assert.deepEqual(wrong, []);
  assert.ok(held > 100, `found ${held}`);
});

test("the raids have no idle release at all", () => {
  const found = scripts.filter(({ world, text }) => NO_IDLE_WORLDS.has(world) && /def (?:give_up|fight_idle|idle_after)\(/.test(text));
  assert.deepEqual(found.map((x) => x.f), []);
});

test("no script waits on a list of squads outside the shared wait", () => {
  const outside = scripts.filter(({ world, text }) => !EXEMPT_WORLDS.has(world) && !text.includes("def squad_gone(")
    && /(?:sleep_until\(.*\b(?:squads_dead|group_dead|arrays_dead)\(\[|^ +fight\(\[)/m.test(text));
  assert.deepEqual(outside.map((x) => x.f.replaceAll("\\", "/")).filter((f) => !NO_SHARED_WAIT.includes(f)), []);
});
