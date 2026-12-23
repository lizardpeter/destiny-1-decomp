// SPDX-License-Identifier: GPL-2.0-or-later
// squad_state (PROTOCOL.md): a squad the client never gives a live count, only record states. In a tester run on Our servers
// (15 Dec, The Coming War) Syrok's squad (taken_knight_squad, never carried on) went state 2, 3, then 1 as it was killed and never
// had a count; every other squad of that placement counted down normally. The states below repeat that order; the counts are synthetic.
import assert from "node:assert/strict";
import { resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";

const WORLD = "mission_darksnow";
const FOLDER = resolve(fileURLToPath(new URL("../../../ps4/scripts/56578", import.meta.url)), WORLD);
const bundlesFile = bundlesPathFor(WORLD);
const skipBs = findBullshcript() ? false : "BullShcript is not present";
const skip = skipBs || (!bundlesFile ? `D1_BUNDLES_DIR is not set to the content export folder holding ${WORLD}.json` : false);
if (skip) console.log(`# squad_state replay skipped: ${skip}`);

const REVEAL = "taken_reveal_base_phase";

async function replay(knightStates) {
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesFile);
  const scripts = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, FOLDER), bundles).scripts;
  const s = await ActivitySession.create({
    activity: WORLD,
    // the assist releases the player-only waits (triggers, cinematics); never the squad ones
    assist: { kinds: new Set(["trigger", "interactable", "cinematic", "ready"]), seconds: 5 },
    bs,
    bundles,
    emit: () => undefined,
    incidents: IncidentTable.load(),
    scripts,
  });
  const messages = [];
  const placed = new Map();
  const reported = new Set();
  let tick = 0;
  const take = (out) => {
    messages.push(...out);
    for (const m of out) {
      if (m.type !== "rows") continue;
      for (const c of m.changes) {
        if (c.kind === "squad" && c.state?.bodies > 0) placed.set(`${c.item.bundle}:${c.item.typeIndex}`, { item: c.item, n: c.state.bodies, name: c.item.name });
      }
    }
  };
  const step = () => take(s.handle({ now: (tick += 1), type: "tick" }));
  const send = (m) => take(s.handle(m));
  send({ type: "start" });
  send({ key: "0", type: "player_spawned" });
  const phases = () => messages.filter((m) => m.type === "phase").map((m) => m.name);
  const isKnight = (p) => p.item.typeIndex === knightIndex && p.item.bundle === knightBundle;
  // the knight row from the export (names only)
  let knightBundle, knightIndex;
  for (const t of s.bundles) for (const r of t.rows) if (r.name === "taken_knight_squad") { knightBundle = t.bundle; knightIndex = r.typeIndex; }
  assert.ok(knightBundle !== undefined, "the export names taken_knight_squad");
  // every non-knight squad is reported alive as it is placed and falls 10 s later; the knight gets only states
  let knightDone = false;
  const standingDown = [];
  for (let sec = 0; sec < 1800 && !phases().some((p) => phases().indexOf(REVEAL) >= 0 && p !== REVEAL && phases().indexOf(p) > phases().indexOf(REVEAL)); sec += 1) {
    for (const p of placed.values()) {
      const k = `${p.item.bundle}:${p.item.typeIndex}`;
      if (isKnight(p)) {
        if (!knightDone && phases().includes(REVEAL)) {
          for (const st of knightStates) { send({ bundle: p.item.bundle, state: st, type: "squad_state", type_index: p.item.typeIndex }); for (let i = 0; i < s.tickHz; i += 1) step(); }
          knightDone = true;
        }
        continue;
      }
      if (!reported.has(k)) {
        reported.add(k);
        // every counting squad also gets record states, the first one BEFORE its count, and a state 1 while it still stands:
        // its counts alone must decide it
        send({ bundle: p.item.bundle, state: 2, type: "squad_state", type_index: p.item.typeIndex });
        send({ bundle: p.item.bundle, count: p.n, type: "squad_alive", type_index: p.item.typeIndex });
        send({ bundle: p.item.bundle, state: 1, type: "squad_state", type_index: p.item.typeIndex });
        if (s.squadDown.has(s.api.itemKey(p.item.bundle, p.item.typeIndex))) standingDown.push(k);
        p.fallAt = sec + 10;
      } else if (p.fallAt === sec) {
        send({ bundle: p.item.bundle, count: 0, type: "squad_alive", type_index: p.item.typeIndex });
      }
    }
    for (let i = 0; i < s.tickHz; i += 1) step();
  }
  return { standingDown, phases: phases(), logs: messages.filter((m) => m.type === "log").map((m) => m.text), knightPlaced: [...placed.values()].some(isKnight) };
}

const after = (r) => r.phases.slice(r.phases.indexOf(REVEAL) + 1);

describe("a squad reported only by its record state (The Coming War, the Taken reveal)", { skip }, () => {
  it("states 2, 3, 1 for the knight end the reveal phase once the other squads have fallen", async () => {
    const r = await replay([2, 3, 1]);
    assert.ok(r.phases.includes(REVEAL), `the reveal phase ran (${r.phases.join(", ")})`);
    assert.ok(r.knightPlaced, "the knight squad was placed");
    assert.deepEqual(r.standingDown, [], "a squad with a count is never taken down by its state");
    assert.ok(after(r).length > 0, `a phase after the reveal started (${r.phases.join(", ")})`);
    assert.ok(r.logs.some((t) => /no live count from the client; its state went to 1 after 2 or 3: taken as down/.test(t)), "the state rule logged itself");
  });
  it("controls: no states, or a state 1 with no 2 or 3 before it, keep the phase waiting on the knight", async () => {
    for (const states of [[], [1], [2, 3]]) {
      const r = await replay(states);
      assert.ok(r.phases.includes(REVEAL), `the reveal phase ran (${states})`);
      assert.deepEqual(after(r), [], `states [${states}]: the knight is never down, the phase holds`);
    }
  });
});
