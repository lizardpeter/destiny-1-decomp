// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// D1_SCRIPTS_RECORDED_TEMPERS=1: a squad goes out with the temperaments the original switched on as it placed it, which no script
// of ours switches on (recorded_temperaments.tsv). Unset, nothing is read and nothing changes.

import { readFileSync } from "node:fs";

// What a squad's value holds (row_reports.mjs).
const MOST = 6;

export const recordedTempersEnv = (env = process.env) => (env.D1_SCRIPTS_RECORDED_TEMPERS ?? "").trim() === "1";

export function recordedRows(path = new URL("./recorded_temperaments.tsv", import.meta.url)) {
  const [head, ...rows] = readFileSync(path, "utf8").split(/\r?\n/).filter((l) => l && !l.startsWith("#"));
  const names = head.split("\t");
  return rows.map((l) => Object.fromEntries(l.split("\t").map((v, i) => [names[i], v])));
}

// The activity's rows as `bundle:typeIndex` -> temperament hashes.
export function recordedTempers(world, rows = recordedRows()) {
  const of = new Map();
  for (const r of rows) {
    if (r.world !== world) continue;
    const key = `${Number.parseInt(r.bundle, 16)}:${r.type_index}`;
    of.set(key, [...(of.get(key) ?? []), Number.parseInt(r.temperament, 16)]);
  }
  return of;
}

// A squad's change as it goes out: once it is asked for bodies or placed, what was recorded for it is on beside its script's own.
export function withRecorded(change, of) {
  const state = change.state;
  const add = of.get(`${change.item.bundle >>> 0}:${change.item.typeIndex}`);
  const placed = state && (state.bodies > 0 || state.roster?.some((n) => n > 0) || state.placedAt != null);
  if (!add || !placed) return change;
  const on = state.temperaments ?? [];
  const more = add.filter((h) => !on.some((x) => x >>> 0 === h)).slice(0, MOST - on.length);
  return more.length ? { ...change, state: { ...state, temperaments: [...on, ...more] } } : change;
}
