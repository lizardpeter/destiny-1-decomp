// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The walk arrival_waits.test.mjs does: every wait for a spot in the main() of every phase script of every world, and which later area
// would prove that a party is past it (waits inside the encounter .es files are not walked). Text and the content export only.

import { existsSync, readdirSync, readFileSync } from "node:fs";
import { dirname, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { bundlesPathFor } from "../src/session.mjs";
import { SPOT_IN } from "../tools/strike-gen/arrival.mjs";

export const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
export const fnv = (s) => [...s].reduce((h, c) => (Math.imul(h, 0x01000193) ^ c.charCodeAt(0)) >>> 0, 0x811c9dc5);
const groupOf = (name) => (name.startsWith("0x") ? Number(name) : /^bundle_[0-9a-f]{8}$/.test(name) ? parseInt(name.slice(7), 16) : fnv(name)) >>> 0;
export const worlds = existsSync(SCRIPTS) ? readdirSync(SCRIPTS).filter((w) => existsSync(join(SCRIPTS, w, "es", w, `${w}.es`))) : [];
const SPOT = /^[\w.\[\]]+\.(reached|is_triggered|was_entered|test_any_inside)\(\)$/;

// Every phase: its place waits, the lines of its main() with a proof each (`lines`, `proofs`), and the bundles of the first later area that lies past them and proves itself. A bundle proves nothing
// when an earlier phase's area or the slice the spot lies in loads it, or when the party may already be in a slice that loads it: the
// script, up to the phase's last spot wait (earlier phases included), uses a bundle beyond its phase's areas, which the client serves
// only from such a slice. `proof` is empty when there is none.
export function phasesOf(world) {
  const dir = join(SCRIPTS, world, "es", world);
  const root = readFileSync(join(dir, `${world}.es`), "utf8");
  const data = JSON.parse(readFileSync(bundlesPathFor(world), "utf8"));
  const { slices } = data;
  const region = [...root.matchAll(/^@phase\("(\w+)",\s*("?)(\w+)\2/gm)].map((m) => ({ name: m[1], hash: m[3].startsWith("0x") ? Number(m[3]) : fnv(m[3]) }));
  const file = new Map([...root.matchAll(/^(\w+) (\w+)\r?$/gm)].map((m) => [m[2], m[1]]));
  const own = new Map();
  const rowBundles = new Map(); // row name -> the bundles that have a row of that name
  for (const b of data.bundles) for (const r of b.rows) rowBundles.set(r.name, (rowBundles.get(r.name) ?? new Set()).add(Number(b.bundle) >>> 0));
  for (const f of readdirSync(join(dir, world)).filter((f) => f.endsWith(".es"))) {
    const text = readFileSync(join(dir, world, f), "utf8");
    const at = /^@activity_bundle\(("?)(\w+)\1\)/m.exec(text);
    // a file written only to make an area's objects (recorded.mjs) is no encounter: nothing waits on it
    if (at && !text.includes("written only for the objects made when its area first loads")) own.set(f.slice(0, -3), { group: groupOf(at[2]), text });
  }
  const loads = (r) => slices.find((s) => s.region_hash === r.hash)?.bundles ?? [];
  const used = new Set(); // bundles the phases so far have used
  return region.flatMap((here, i) => {
    const path = join(dir, world, `${file.get(here.name)}.esp`);
    if (!existsSync(path)) return [];
    const mission = readFileSync(path, "utf8");
    // [the first phase whose area is past the spot, the slice set the spot lies in]
    const [min, spotSlice] = SPOT_IN[`${world} ${i + 1}`] ?? [i + 2, undefined];
    const waits = placeWaits(mission, own);
    const lines = mainLines(mission);
    const last = waits.length ? lines.lastIndexOf(waits.at(-1).line) : lines.length;
    const uses = (some) => {
      for (const line of some) {
        // an arrival term is what this rule decides, not evidence. Nor is a recorded order (recorded.mjs): the original gives some of
        // them for a bundle the party's slice does not load (The Undying Mind's hypogeum doors, from the lower garden)
        for (const [, word] of line.replace(/( or )?\b\w+\.(?:entered|passed)\(\)|\b\w+\.(?:(?:make|open)_recorded(?:_\d+)?|make_area)\(\)/g, "").matchAll(/(?<![\w.])([A-Za-z_]\w*)/g)) {
          if (own.has(word)) used.add(own.get(word).group);
          else if (rowBundles.get(word)?.size === 1) used.add([...rowBundles.get(word)][0]);
        }
      }
    };
    uses(lines.slice(0, last));
    const before = new Set(used);
    const near = new Set(region.slice(0, i + 1).flatMap(loads));
    const inSpot = new Set(slices.find((s) => s.slice_set === spotSlice)?.bundles ?? []);
    for (const group of used) if (!near.has(group)) for (const s of slices) if (s.bundles.includes(group)) s.bundles.forEach((b) => inSpot.add(b));
    const excluded = [...own].filter(([, e]) => inSpot.has(e.group)).map(([name]) => name);
    uses(lines.slice(last));
    let proof = [];
    let at;
    for (let j = min - 1; j < region.length && proof.length === 0; j++) {
      const earlier = new Set(region.slice(0, j).flatMap(loads));
      if (region[j].hash === here.hash) continue;
      proof = [...own].filter(([, e]) => loads(region[j]).includes(e.group) && !earlier.has(e.group) && !inSpot.has(e.group)).map(([name]) => name);
      at = j + 1;
    }
    // the same for any other wait of main(): what the phases before and this one's lines up to it use is where the party may be
    // The same answer for every line of main() (a wait on a fight, console or flag stands where the lines up to it put the party): the
    // first later area that loads a bundle the party cannot be in yet. `loaded` is all that area loads.
    const after = new Set(used);
    const proofs = lines.map((_, k) => {
      used.clear();
      before.forEach((g) => used.add(g));
      uses(lines.slice(0, k + 1));
      const there = new Set(slices.find((s) => s.slice_set === spotSlice)?.bundles ?? []);
      for (const group of used) if (!near.has(group)) for (const s of slices) if (s.bundles.includes(group)) s.bundles.forEach((b) => there.add(b));
      for (let j = min - 1; j < region.length; j++) {
        if (region[j].hash === here.hash) continue;
        const earlier = new Set(region.slice(0, j).flatMap(loads));
        const found = [...own].filter(([, e]) => loads(region[j]).includes(e.group) && !earlier.has(e.group) && !there.has(e.group)).map(([name]) => name);
        if (found.length) return { proof: found, loaded: new Set(loads(region[j])) };
      }
      return { proof: [] };
    });
    used.clear();
    after.forEach((g) => used.add(g));
    return [{ phase: i + 1, proof, at: proof.length ? at : undefined, excluded, own, mission, path, waits, lines, proofs }];
  });
}

// (the recorded lines and sounds after it run beside it: a wait there holds nobody)
const mainLines = (mission) => mission.slice(mission.indexOf("script main():")).split("\n# recorded sequences (")[0].split(/\r?\n/).map((l) => l.replace(/\s*#.*$/, "").trim()).filter(Boolean);

// The waits of a phase's main() that wait for a spot: { cond, key (the spots' names), last (only spot or timed waits follow) }.
export function placeWaits(mission, own) {
  const lines = mainLines(mission);
  const spot = (c) => {
    if (SPOT.test(c)) return true;
    const call = /^(?:(\w+)\.)?(\w+)\(\)$/.exec(c);
    const text = call && (call[1] ? own.get(call[1])?.text : mission);
    const body = text && new RegExp(`^def ${call[2]}\\(\\):\\r?\\n    return (.+?)\\r?$`, "m").exec(text)?.[1];
    return Boolean(body) && body.split(" or ").every(spot);
  };
  // every way out of the wait asks for a spot, alone or with something else (`spot.reached() and x.ready()`)
  const place = (line) => {
    const cond = /^sleep_until\((.*?)(?:, [\d.]+)?\)$/.exec(line)?.[1]; // with or without how often it is asked
    const ways = cond?.split(" or ").filter((c) => !/\.(entered|passed)\(\)$/.test(c));
    const spots = ways?.map((c) => c.split(" and ").find(spot));
    return spots?.length && spots.every(Boolean) ? { cond, line, key: spots.map((c) => c.replace(SPOT, (all) => all.slice(0, all.lastIndexOf(".")))).join("+") } : undefined;
  };
  const waits = lines.filter((l) => /^(sleep_until|fight|while)\b/.test(l));
  return waits.flatMap((line, k) => {
    const found = place(line);
    return found ? [{ ...found, last: waits.slice(k + 1).every(place) }] : [];
  });
}

// The waits of a phase's main() that end by something in an area (a fight, console or flag of an encounter, or a console's use) and
// could also end on arrival: untimed, not a spot wait, with a later area that does not load the encounter as well. { cond, key (what is
// asked), areas (the encounters whose passed() or entered() the wait takes), proof }.
export function fightWaits(phase) {
  const spots = new Set(phase.waits.map((w) => `sleep_until(${w.cond})`));
  return phase.lines.flatMap((line, k) => {
    const cond = /^sleep_until\((.*)\)$/.exec(line)?.[1];
    if (!cond || spots.has(line) || /cine|bookend/i.test(cond)) return [];
    const asked = [...cond.matchAll(/(?<![\w.])(\w+)((?:\.\w+)+)\(/g)].map((m) => [m[1], m[2].split(".").pop()])
      .filter(([who, what]) => what !== "entered" && what !== "passed" && (phase.own.has(who) || /(^|_)used$/.test(what)));
    const { proof, loaded } = phase.proofs[k];
    if (!asked.length || !proof.length || asked.every(([who]) => phase.own.has(who) && loaded.has(phase.own.get(who).group))) return [];
    const areas = [...cond.matchAll(/(\w+)\.(?:entered|passed)\(\)/g)].map((m) => m[1]);
    return [{ cond, key: asked.map((a) => a[1]).join("+"), areas, proof }];
  });
}
