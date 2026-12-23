// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a replay's client says about the squads: a client that reports. The shared wait on a squad (tools/strike-gen/carry.mjs) holds every wait
// until the game has reported at least one squad alive in the world, and a boss (or a squad of the world's last fight) is never carried on, so a
// whole-mission replay with no client at all completes nothing by itself. This helper stands in for the client the way the sidecar's
// squad_alive message does: a count of `alive` once a squad has bodies, then 0 after `fall` script seconds (ours: replay values). Squads that are
// transports (carry.mjs transportTest()) are never reported: the original never shows them fall, and the waits do not wait on them.
//
// Not under test/ because node --test runs every file there as a test.
import { transportTest } from "../strike-gen/carry.mjs";

export const FALL_AFTER = 30; // script seconds (ours, a replay value)

// session: the ActivitySession; bundles: its content export (readBundlesFile). options: { fall, alive, skip(row), only(row) }
export function clientReporter(session, bundles, options = {}) {
  const fall = options.fall ?? FALL_AFTER;
  const alive = options.alive ?? 1;
  const isTransport = transportTest();
  const skip = options.skip ?? isTransport;
  const rows = new Map();
  for (const { bundle, rows: list } of bundles.bundles) for (const r of list) if (r.typeId === 1) rows.set(`${bundle >>> 0}:${r.typeIndex}`, r);
  const state = new Map(); // key -> { placedAt, at, down }
  const reported = [];
  const send = (key, count) => {
    const [bundle, typeIndex] = key.split(":").map(Number);
    session.handle({ bundle, count, type: "squad_alive", type_index: typeIndex });
  };
  return {
    reported,
    // call with each tick's messages
    observe(out) {
      const now = session.runtime.now;
      for (const m of out) {
        if (m.type !== "rows") continue;
        for (const c of m.changes) {
          if (c.kind !== "squad" || !(c.state.bodies > 0)) continue;
          const key = `${c.item.bundle >>> 0}:${c.item.typeIndex}`;
          const row = rows.get(key);
          if (!row || skip(row) || (options.only && !options.only(row, key))) continue;
          const had = state.get(key);
          if (had && had.placedAt === c.state.placedAt) continue;
          state.set(key, { at: now, down: false, placedAt: c.state.placedAt });
          reported.push({ at: now, name: row.name });
          send(key, alive);
        }
      }
      for (const [key, s] of state) {
        if (s.down || now - s.at < fall) continue;
        s.down = true;
        send(key, 0);
      }
    },
  };
}

// Only the squads the rules never carry on (bosses, by carry.mjs bossTest()): the older helper's behaviour, for replays that exercise the carry-on of the rest.
export function bossReporter(session, bundles, options = {}) {
  return clientReporter(session, bundles, { ...options, only: (row) => bossTestRow(row) });
}
import { bossTest } from "../strike-gen/carry.mjs";
const bossTestRow = bossTest();
