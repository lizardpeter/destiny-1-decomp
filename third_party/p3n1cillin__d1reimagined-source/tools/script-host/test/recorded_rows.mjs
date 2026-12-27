// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// For the replay tests that list a world's device writes exactly: the rows recorded.mjs opens at a phase's start, which
// recorded_orders.test.mjs checks, as "<bundle>:<typeIndex>".
import { SITES } from "../tools/strike-gen/recorded_data.mjs";

export function recordedRows(world, bundles) {
  const asked = new Set(SITES.filter(([w]) => w === world).flatMap(([, , bundle, names]) => names.split(" ").map((n) => `${bundle}:${n}`)));
  return new Set(bundles.bundles.flatMap((b) => b.rows.filter((r) => asked.has(`${b.bundle >>> 0}:${r.name}`)).map((r) => `${b.bundle >>> 0}:${r.typeIndex}`)));
}
