// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A door that a recording of the original shows shut when its area loads, and opening later, is not ordered open by the code
// that runs as the area or its objective starts. Script text only: it needs nothing private, and says nothing about a door
// in game.

import assert from "node:assert/strict";
import { readFileSync } from "node:fs";
import test from "node:test";
import { worldScripts } from "../tools/strike-gen/recorded.mjs";

// world -> the doors, the blocks that may order them open, the line that calls the first of them and the line it follows
const LATER = [
  ["act_moon_m1_launchtubes", ["o_gate_intro"], ["begin_gate", "unlock_gate"], "bundle_43f9e8c0.unlock_gate()", "pf_objective_button_false.finish()"],
];

const openers = (world, door) => worldScripts(world).flatMap((file) => {
  let block;
  return readFileSync(file, "utf8").replace(/\r/g, "").split("\n").flatMap((line) => {
    block = /^(?:def|script) (\w+)\(/.exec(line)?.[1] ?? block;
    return new RegExp(`^\\s+(?:\\w+\\.)?${door}\\.(?:set|snap)_device_position\\(1\\)`).test(line) ? [block] : [];
  });
});

test("a door that opens later is not ordered open as its area or objective starts", () => {
  for (const [world, doors, blocks, call, after] of LATER) {
    for (const door of doors) assert.deepEqual(openers(world, door).sort(), blocks, `${world} ${door}`);
    const callers = worldScripts(world).map((file) => readFileSync(file, "utf8").split(/\r?\n/).map((l) => l.replace(/\s*#.*/, "").trim()))
      .filter((lines) => lines.includes(call));
    assert.equal(callers.length, 1, `${world}: ${call}`);
    assert.ok(callers[0].indexOf(after) >= 0 && callers[0].indexOf(after) < callers[0].indexOf(call), `${world}: ${call} follows ${after}`);
  }
});
