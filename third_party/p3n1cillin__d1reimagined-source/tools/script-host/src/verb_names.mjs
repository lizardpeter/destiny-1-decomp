// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// BullShcript looks a field of a bound row up as a row first, by the 32-bit hash of "<row>.<field>" and of the field alone, and
// takes it for a verb only when there is none. Two names can have one hash: in King's Fall (56578) that of
// "sq_lurk[2].activate_temperament" is that of "lifetime", so the verb came back as a row, and the thread that called it ended
// ("Attempt to call a table value"). Here a verb's name stays the verb's, unless the content really has a row called that.

const rowNames = new Set();
let done = false;

export function keepVerbs(bs, bundles) {
  for (const tag of bundles ?? []) for (const row of tag.rows ?? []) if (row.name) rowNames.add(row.name);
  if (done) return;
  done = true;
  const { BoundInstance, LuaHostObject, boundObjectOf, nativeRegistry } = bs;
  const table = Object.getPrototypeOf(new BoundInstance({ types: {} }, {}, "", undefined, {}).object);
  const { get } = table;
  table.get = function (key) {
    const value = get.call(this, key);
    if (typeof key !== "string" || !nativeRegistry.lookup(key)) return value;
    const found = boundObjectOf(value);
    if (!found?.row || rowNames.has(found.path) || rowNames.has(key)) return value;
    return LuaHostObject.prototype.get.call(this, key);
  };
}
