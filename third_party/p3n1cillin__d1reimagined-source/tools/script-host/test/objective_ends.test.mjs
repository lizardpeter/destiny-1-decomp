// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Where recordings of the original show the moment an objective ends, the phase script ends it there: the wait on that event, the
// delay after it, then finish(), with no later fight held in front. Reads the script text only (no export needed). Offline: nothing
// here says it plays so in game.
import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";

const ROOT = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// world, phase file number, objective, the event, the seconds after it, what is waited on instead when the event was never reported
const ENDS = [
  ["mars_portal_2", 1, "pf_obj_mesa_garage", "enc_gatehouse_portal2.begin_cave()", 3.2, "enc_gatehouse_portal2.cave_cleared() or enc_gatehouse_outer_portal2.passed()"],
  ["mars_portal_2_com01", 1, "pf_obj_mesa_garage", "enc_gatehouse_portal2_com01.begin_cave()", 3.2, "enc_gatehouse_portal2_com01.cave_cleared() or enc_gatehouse_outer_portal2_com01.passed()"],
  ["strike_tracker", 2, "pf_bring_charge", "strike_tracker_southerntides.open_last_gate()", 0],
  ["act_cosmo_m1_dome_a", 1, "obj_m1_o1b", "sleep_until(enc_dome_a_m1.placement_used())", 7],
  ["act_cosmo_m2_dome_c", 2, "obj_m2_o2b", "bundle_96268dc5.disarm_arrays()", 2],
  ["act_moon_m4_uppercitadel", 4, "pf_objective_uppercitadel_relic", "if enc_uppercitadel_m4.relic_held():", 1],
];

// the statements of main(), comments and waypoint lines left out
const statements = (world, n) => readFileSync(resolve(ROOT, world, "es", world, world, `${world}_mission${n}.esp`), "utf8")
  .split("script main():")[1].split("\n").map((l) => l.replace(/\s+#.*$/, "").trim())
  .filter((l) => l && !l.startsWith("#") && !l.includes("nav_point"));

describe("objectives end when the original's do", () => {
  for (const [world, n, objective, event, delay, otherwise] of ENDS)
    it(`${world} ${objective}: ${delay} s after ${event}`, () => {
      const lines = statements(world, n);
      const end = lines.indexOf(`${objective}.finish()`);
      assert.ok(end > 0, "the objective is finished");
      const before = lines.slice(0, end);
      if (otherwise) {
        assert.equal(before.pop(), `sleep_until(${otherwise})`);
        assert.equal(before.pop(), "else:");
      }
      if (delay) assert.equal(before.pop(), `sleep(${delay})`);
      if (otherwise) assert.equal(before.pop(), "if used:");
      assert.equal(before.pop(), event);
    });
});
