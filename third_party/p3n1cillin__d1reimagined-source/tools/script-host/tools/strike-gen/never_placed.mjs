// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Only the enemies the original placed: ps4/fixtures/56578/scripts/never-placed.tsv lists the groups no recording shows placed
// in a step that was played. dropNeverPlaced() takes the "out" ones out of a script's placements and waits (their declaration
// stays). The generators' write() runs it on every script; the hand-kept scripts hold its result (never_placed.test.mjs).
import { readFileSync } from "node:fs";
import path from "node:path";
import { fnv1 } from "./h.mjs";

const TSV = new URL("../../../../ps4/fixtures/56578/scripts/never-placed.tsv", import.meta.url);
export const NEVER_PLACED = readFileSync(TSV, "utf8").split(/\r?\n/).filter((l) => l && !l.startsWith("#"))
  .map((l) => { const [bundle, world, row, status, reason] = l.split("\t"); return { bundle: Number(bundle), world, row, status, reason }; });

// The script names to leave out of one file. A .es names its bundle in @activity_bundle; a phase's .esp has none: its rows are
// <phase>.<name> of its world, and the phase is in the file's header. An .esp without it, in a world with such rows, throws.
export function neverPlacedIn(file, text) {
  const out = NEVER_PLACED.filter((r) => r.status === "out");
  if (!file.endsWith(".esp")) {
    const m = /@activity_bundle\((?:"([^"]+)"|(0x[0-9a-fA-F]+))\)/.exec(text);
    if (!m) return [];
    const bundle = m[1] ? fnv1(m[1]) >>> 0 : Number(m[2]);
    return out.filter((r) => r.bundle === bundle).map((r) => r.row);
  }
  const phase = /^# Phase \d+, (\w+)/m.exec(text)?.[1];
  const world = path.basename(path.dirname(file));
  const rows = out.filter((r) => r.world === world && r.row.includes("."));
  if (rows.length && !phase) throw new Error(`${file}: no "# Phase N, <name>" header`);
  return rows.filter((r) => r.row.startsWith(`${phase}.`)).map((r) => r.row.slice(phase.length + 1));
}

export function dropNeverPlaced(file, text) {
  let t = text;
  for (const name of neverPlacedIn(file, text)) {
    const waits = [...t.matchAll(new RegExp(`\\b(cw_\\d+)\\.observe\\(${name}, `, "g"))].map((m) => m[1]);
    t = t
      // its wait instance: the mark, the check, the clock's look at it and the declaration
      .replace(new RegExp(`^ +if sq == ${name}:\\n +(return )?cw_\\d+\\.(mark|gone|still_for)\\(.*\\n`, "gm"), "")
      .replace(new RegExp(`^ +if sq == ${name}:\\n +return sq\\.was_reported_alive\\(\\).*\\n`, "gm"), "")
      .replace(new RegExp(`^ +held = cw_\\d+\\.observe\\(${name}, .*\\n`, "gm"), "")
      .replace(new RegExp(`^ +cw_\\d+\\.give_up\\("${name}", .*\\n`, "gm"), "")
      // its placement and orders
      .replace(new RegExp(`^[ \\t]*(carry_mark|arm_squad)\\(${name}\\)[ \\t]*(#.*)?\\n`, "gm"), "")
      .replace(new RegExp(`^[ \\t]*field\\(${name}, .*\\n`, "gm"), "")  // a script's own "order and place"
      .replace(new RegExp(`^[ \\t]*${name}(__\\w+)?\\.(place|set_objective|set_task)\\(.*\\n`, "gm"), "")
      // its place in a list
      .replace(/\[((?:[^[\]\n]|\[\d+\])*)\]/g, (all, inner) => {
        const items = inner.split(",").map((x) => x.trim());
        return items.includes(name) ? `[${items.filter((x) => x !== name).join(", ")}]` : all;
      });
    for (const cw of waits) t = t.replace(new RegExp(`${cw}\\.pending\\(\\) or | or ${cw}\\.pending\\(\\)`, "g"), "");
    for (const cw of waits) t = t.replace(new RegExp(`^\\w+_squadwait ${cw}\\n`, "m"), "");
  }
  // a call that had nothing else
  return t === text ? t : t.replace(/^[ \t]+(fight|place_squads|place_group|place_all|sleep_until\((squads|group)_dead)\(\[\](, \[\])?\)\)?[ \t]*(#.*)?\n/gm, "");
}
