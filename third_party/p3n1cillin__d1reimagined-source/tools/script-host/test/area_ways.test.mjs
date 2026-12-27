// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A way on that the original has from the moment its area loads is made before the mission first waits for the party,
// or is listed in NOT_AT_START with the reason. Needs the content export (D1_BUNDLES_DIR); offline: what a script replay
// sends in its first seconds.

import assert from "node:assert/strict";
import { fileURLToPath } from "node:url";
import { join } from "node:path";
import test from "node:test";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { NOT_AT_START, WAYS } from "./area_ways_data.mjs";

const SCRIPTS = fileURLToPath(new URL("../../../ps4/scripts/56578", import.meta.url));
const skip = bundlesPathFor(Object.keys(WAYS)[0], process.env) ? false : "no content export (set D1_BUNDLES_DIR)";

test("every recorded way on that comes with its area is made as the mission starts, or left out with a reason", { skip }, async () => {
  const bs = await loadBullshcript();
  const missing = [], stale = [], twice = [];
  for (const [world, ways] of Object.entries(WAYS)) {
    const bundles = readBundlesFile(bundlesPathFor(world, process.env));
    const names = new Map(bundles.bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeId}:${r.typeIndex}`, r.name])));
    const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
    const session = await ActivitySession.create({ activity: world, assist: { kinds: new Set(["ready"]), seconds: 1 }, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0, scripts: synth.scripts });
    const made = new Map(); // "bundle:name" -> the incarnations it stood with
    const take = (messages) => {
      for (const m of messages) {
        if (m.type !== "rows") continue;
        for (const { item, kind, state } of m.changes) {
          if (kind !== "object" || !state.present) continue;
          const key = `${(item.bundle >>> 0).toString(16).padStart(8, "0")}:${names.get(`${item.bundle >>> 0}:${item.typeId}:${item.typeIndex}`)}`;
          (made.get(key) ?? made.set(key, new Set()).get(key)).add(state.incarnation);
        }
      }
    };
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    for (let tick = 1; tick <= 6 * session.tickHz; tick++) take(session.handle({ now: tick, type: "tick" }));
    const left = new Set(Object.values(NOT_AT_START).flatMap((w) => w[world]?.split(" ") ?? []));
    for (const way of ways.split(" ")) {
      if (!made.has(way) && !left.has(way)) missing.push(`${world} ${way}`);
      if (made.has(way) && left.has(way)) stale.push(`${world} ${way}`);
      if (made.get(way)?.size > 1) twice.push(`${world} ${way}`);
    }
  }
  assert.deepEqual(missing, [], "not made at the start and not left out");
  assert.deepEqual(stale, [], "left out, but made at the start");
  assert.deepEqual(twice, [], "made more than once");
});
