// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Devils' Lair (cosmo_portal_1) and Sepiks Perfected (strike_starfish): every squad that fights gets an AI objective and a task of it
// before it is placed (tools/strike-gen/lair_orders.mjs). The first reads the
// committed scripts; the second checks the tasks against the private content export and skips without D1_BUNDLES_DIR, saying so.
// Offline: nothing here says a strike works in game.

import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { neverPlacedIn } from "../tools/strike-gen/never_placed.mjs";
import { lairOrders } from "../tools/strike-gen/lair_orders.mjs";
import { fnv1 } from "../tools/strike-gen/h.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const WORLDS = {
  cosmo_portal_1: ["enc_refinery_portal1", "enc_blast_portal1", "enc_ship_portal1"],
  strike_starfish: ["enc_refinery_starfish", "enc_blast_starfish", "enc_ship_starfish"],
};
const NO_ORDERS = /^sq_(dropship_|(arc|solar|void)_cannon|bossbattle_cannon_support_)/; // transports and cannons
const read = (world, file) => readFileSync(join(SCRIPTS, world, "es", world, world, file), "utf8");

describe("the orders of the Devils' Lair squads", () => {
  for (const [world, bundles] of Object.entries(WORLDS)) {
    it(`${world}: every squad that fights has an objective and a task before it is placed`, () => {
      for (const bundle of bundles) {
        const text = read(world, `${bundle}.es`);
        const squads = [...text.matchAll(/^squad (\w+)$/gm)].map((m) => m[1]);
        assert.ok(squads.length > 0, bundle);
        const left = neverPlacedIn(`${bundle}.es`, text);  // never placed by the original: not in the script
        for (const sq of squads.filter((s) => !left.includes(s))) {
          const order = lairOrders(sq);
          if (NO_ORDERS.test(sq)) { assert.equal(order, null, `${sq} takes no order`); continue; }
          assert.ok(order, `${bundle}: ${sq} has no order`);
          const [objective, task] = order;
          assert.match(text, new RegExp(`^objective ${objective}$`, "m"));
          assert.match(text, new RegExp(`${sq}\\.set_objective\\(${objective}\\)\\n\\s+${sq}\\.set_task\\("${task}"\\)\\n(\\s+carry_mark\\(${sq}\\)\\n)?\\s+${sq}\\.place\\(\\)`), `${bundle}: ${sq}`);
        }
      }
    });
  }

  for (const world of Object.keys(WORLDS)) {
    const file = process.env.D1_BUNDLES_DIR && join(process.env.D1_BUNDLES_DIR, `${world}.json`);
    const skip = file && existsSync(file) ? false : `D1_BUNDLES_DIR is not set to the content export folder holding ${world}.json`;
    it(`${world}: each task is one of its objective's`, { skip }, () => {
      const { bundles } = JSON.parse(readFileSync(file, "utf8"));
      for (const bundle of WORLDS[world]) {
        const rows = bundles.find((b) => b.bundle >>> 0 === fnv1(bundle)).rows;
        const ordered = rows.filter((r) => r.typeId === 1 && lairOrders(r.name));
        assert.ok(ordered.length > 0, bundle);
        for (const { name } of ordered) {
          const [objective, task] = lairOrders(name);
          const tasks = rows.find((r) => r.typeId === 3 && r.name === objective)?.tasks.map((t) => t.name >>> 0);
          assert.ok(tasks?.includes(/^0x/i.test(task) ? Number(task) : fnv1(task)), `${bundle}: ${name} ${objective} ${task}`);
        }
      }
    });
  }
});

const noReplay = bundlesPathFor("cosmo_portal_1", process.env) ? false : "no content export (set D1_BUNDLES_DIR)";
if (noReplay) console.log(`# Sepiks Prime's death skipped: ${noReplay}`);
describe("Sepiks Prime's death (replay)", { skip: noReplay }, () => {
  it("takes those who joined the fight with him", async () => {
    const W = "cosmo_portal_1";
    const bs = await loadBullshcript();
    const bundles = readBundlesFile(bundlesPathFor(W, process.env));
    const { scripts } = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, W)), bundles);
    const session = await ActivitySession.create({ activity: W, bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 6, scripts });
    const rows = bundles.bundles.flatMap((b) => b.rows.map((r) => ({ ...r, bundle: b.bundle })));
    const killed = new Set();
    const take = (out) => {
      for (const c of out.filter((m) => m.type === "rows").flatMap((m) => m.changes)) {
        if (c.kind === "squad" && c.state.killed > 0) killed.add(rows.find((r) => r.bundle === c.item.bundle && r.typeIndex === c.item.typeIndex).name);
      }
    };
    const tell = (type, name, more) => {
      const r = rows.find((x) => x.name === name);
      take(session.handle({ type, bundle: r.bundle, type_index: r.typeIndex, ...more }));
    };
    const wait = (seconds) => { for (let i = 0; i < seconds * session.tickHz; i++) take(session.handle({ now: session.ticks + 1, type: "tick" })); };
    take(session.handle({ type: "start" }));
    take(session.handle({ key: "0", type: "player_spawned" }));
    wait(20);
    for (const n of ["sq_bossbattle_boss01", "sq_bossbattle_reinf01", "sq_bossbattle_shanks01"]) tell("squad_alive", n, { count: 1 });
    tell("actor_alive", "sq_bossbattle_boss01__servitor", { alive: true });
    wait(4);
    assert.deepEqual([...killed], [], "nobody while he stands");
    tell("squad_tally", "sq_bossbattle_boss01", { tally: [1] });
    tell("actor_alive", "sq_bossbattle_boss01__servitor", { alive: false });
    tell("squad_alive", "sq_bossbattle_boss01", { count: 0 });
    wait(10);
    for (const n of ["sq_bossbattle_reinf01", "sq_bossbattle_shanks01"]) assert.ok(killed.has(n), n);
    assert.ok(!killed.has("sq_bossbattle_boss01"));
  });
});
