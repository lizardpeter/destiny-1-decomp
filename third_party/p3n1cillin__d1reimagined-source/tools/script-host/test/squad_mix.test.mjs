// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A squad of several kinds goes out with bodies of each, in every world and with none of the settings that belong to a few
// activities (D1_AH_SCRIPTS_ROWS_ACTIVITIES): each squad of the content export goes through a session's own way out. Skipped without
// the export.

import assert from "node:assert/strict";
import { readdirSync } from "node:fs";
import { dirname, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { it } from "node:test";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { rowsOn } from "../src/row_reports.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const worlds = readdirSync(SCRIPTS, { withFileTypes: true }).filter((d) => d.isDirectory() && bundlesPathFor(d.name, process.env)).map((d) => d.name);

it("sends a squad's kinds as the content mixes them, in every world", { skip: worlds.length ? false : "no content export (set D1_BUNDLES_DIR)" }, async () => {
  process.env.D1_AH_SCRIPTS_SQUAD_CELLS = "1";
  try {
    assert.equal(rowsOn(), false, "none of the few activities' settings");
    const bs = await loadBullshcript();
    let seen = 0;
    for (const world of worlds) {
      const bundles = readBundlesFile(bundlesPathFor(world, process.env));
      const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, resolve(SCRIPTS, world)), bundles);
      if (!scripts.activity(world)) continue;
      const session = await ActivitySession.create({ activity: world, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), scripts });
      for (const { bundle, rows } of bundles.bundles) {
        for (const row of rows.filter((r) => r.typeId === session.types.Squad && r.cells?.length > 1)) {
          const bodies = row.cells.reduce((sum, n) => sum + Number(n), 0);
          if (bodies === 0) continue;
          session.runtime.writer.set({ ...row, bundle }, { kind: "squad", state: { wave: 0, bodies } }, "test");
          assert.deepEqual(session.changes.at(-1)?.state.roster, row.cells.map(Number), `${world}: ${row.name}`);
          seen++;
        }
      }
    }
    assert.ok(seen > 0);
  } finally {
    delete process.env.D1_AH_SCRIPTS_SQUAD_CELLS;
  }
});
