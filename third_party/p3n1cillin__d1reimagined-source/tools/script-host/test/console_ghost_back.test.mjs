// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A Ghost console's scan ends with its object deleted (our stand-in, so the Ghost comes back), or the console is on the list of
// those kept. A walk of every script's text; needs nothing private. Nothing here says a Ghost comes back in game.

import assert from "node:assert/strict";
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");

// Kept (scan_standing): the object may be a prop the party sees. Not seen in game, either way.
const KEPT = {
  "act_mars_m01_valley:scp_placement_monitor": "a monitor, and the mission's last console",
  "act_moon_m1_launchtubes:pf_placement_m1_terminal": "a terminal; the bundle also asks its object whether the party has passed",
  "act_venus_m01_engineering:pf_sensor01": "a sensor terminal",
  "act_venus_m01_engineering:pf_sensor02": "a sensor terminal",
  "act_venus_m05_vault:pf_ia_vault_terminal": "a terminal, and the mission's last console",
};

const filesOf = (dir) =>
  readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
    e.isDirectory() ? filesOf(join(dir, e.name)) : /\.(es|esp|esu)$/.test(e.name) ? [{ name: e.name, text: readFileSync(join(dir, e.name), "utf8").replaceAll("\r\n", "\n") }] : []);

describe("every console with scan()", () => {
  it("deletes its object at the end of the scan, or is listed as kept", () => {
    const kept = [];
    let deletes = 0;
    for (const world of readdirSync(SCRIPTS, { withFileTypes: true }).filter((d) => d.isDirectory()).map((d) => d.name)) {
      const files = filesOf(join(SCRIPTS, world));
      const all = files.map((f) => f.text).join("\n");
      for (const f of files.filter((f) => f.name.endsWith(".esu") && /^def scan\(/m.test(f.text))) {
        assert.match(f.text, /set_device_position\(1\)\n {4}sleep\(1\).*\n {4}if used\(\) and not scan_stays:\n {8}_object\.delete_object\(\)/, `${world}: ${f.name}`);
        for (const [, n] of all.matchAll(new RegExp(`^${f.name.slice(0, -4)} (\\w+)$`, "gm"))) {
          if (new RegExp(`\\b${n}\\.scan_standing\\(`).test(all)) kept.push(`${world}:${n}`);
          else if (new RegExp(`\\b${n}\\.scan\\(`).test(all)) deletes++;
        }
      }
    }
    assert.deepEqual(kept.sort(), Object.keys(KEPT).sort());
    assert.ok(deletes >= 15, String(deletes));
  });
});
