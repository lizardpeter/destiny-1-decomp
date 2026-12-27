// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every Ghost console's scan ends. The player's Ghost comes back when the used object's device position reaches 1; many
// scripts never order one. A console is placement-shaped (rows <name>._object and <name>._object_filter in one bundle).
// A console whose scripts order it anywhere (X.scan(), X.scan_standing(), X._object.set_device_position()) is theirs, however late their 1
// comes. For any other, if it still has no non-zero position 6 s after an accepted use, position 1 is ordered here, as a
// script's set_device_position would.

// About the middle of the scan times in recordings of the original.
export const SCAN_SECONDS = 6;

// The script members whose console the scripts order themselves.
const ORDERS = /\b(\w+)(?:\.scan(?:_standing)?\(|\._object\.(?:set|snap)_device_position\()/g;

export class ConsoleScans {
  constructor(bs, runtime, bundles, types, scripts, log) {
    const theirs = new Set(scripts.flatMap((text) => [...text.matchAll(ORDERS)].map((m) => m[1])));
    this.bs = bs;
    this.runtime = runtime;
    this.log = log;
    this.names = new Map(); // object-state key -> row name, consoles only
    for (const { bundle, rows } of bundles) {
      const all = new Set(rows.map((r) => r.name));
      for (const r of rows) {
        if (r.typeId !== types.Object || !r.name?.endsWith("._object") || !all.has(`${r.name}_filter`)) continue;
        if (theirs.has(r.name.slice(0, -"._object".length).split(".").pop())) continue;
        this.names.set(`${bundle >>> 0}:${types.Object}:${r.typeIndex}`, r.name);
      }
    }
    this.types = types;
    this.pending = new Map(); // key -> { at, incarnation }
    this.taken = new Map(); // key -> the arming already used; a client repeats its used latch
    this.mine = new Map(); // key -> the revision of the order made here
  }

  key(row) {
    return `${row.bundle >>> 0}:${row.typeId ?? this.types.Object}:${row.typeIndex}`;
  }

  state(key) {
    return this.runtime.context?.objectStates.get(key);
  }

  // An accepted use of a console: offered to players, and not this arming's use again.
  used(row) {
    const key = this.key(row);
    const state = this.names.has(key) ? this.state(key) : undefined;
    if (!state?.present || state.interactableDisabled || !(state.interactableEnabled || state.interactableFilter)) return;
    const arming = `${state.incarnation}:${state.interactableUsedStamp}`;
    if (this.taken.get(key) === arming) return;
    this.taken.set(key, arming);
    this.pending.set(key, { at: this.runtime.now + SCAN_SECONDS, incarnation: state.incarnation });
  }

  // The client's used latch (an `interactable` message).
  interactable(row, sense) {
    if (sense.used && sense.usedStamp >= (this.state(this.key(row))?.interactableUsedStamp ?? 0)) this.used(row);
  }

  // The interaction incident: the consoles the runtime marks used while `report` runs.
  interaction(report) {
    const fresh = [...this.runtime.objects].filter((o) => o.row && this.names.has(this.key(o.row)) && !o.objectRow.interacted);
    report();
    for (const o of fresh) if (o.objectRow.interacted) this.used(o.row);
  }

  // After the scripts' tick, so an order of theirs at the same moment wins.
  tick(ended) {
    if (ended) this.forget();
    for (const [key, { at, incarnation }] of this.pending) {
      if (this.runtime.now < at) continue;
      this.pending.delete(key);
      const state = this.state(key);
      if (!state?.present || state.incarnation !== incarnation) continue;
      if (state.devicePosition !== 0 && state.deviceRevision !== this.mine.get(key)) continue;
      const handle = [...this.runtime.objects].find((o) => o.row && this.key(o.row) === key);
      if (!handle) continue;
      this.bs.nativeRegistry.lookup("set_device_position")(handle, [1], "set_device_position");
      this.mine.set(key, state.deviceRevision);
      this.log(`console: ${this.names.get(key)} has no scan order of its own; the Ghost is called back after ${SCAN_SECONDS} s`);
    }
  }

  cleared(items) {
    for (const row of items) {
      const key = this.key(row);
      this.pending.delete(key);
      this.taken.delete(key);
    }
  }

  forget() {
    this.pending.clear();
    this.taken.clear();
  }
}
