// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A Vex warp gate's channel 0x175B82AA on its gate member (a row "<squad>__gate" of the one gate prefab), which the original
// sends soon after the gate is placed; what it shows (the gate's glow) is expected from that, not seen. No script writes the
// channel, so the host does: each time the member's row has gone out placed under a new incarnation (first, and after a wipe,
// remove() or kill() and place()), on that same incarnation, or the client would take the gate away and make another. It only
// ever follows a row that went out: a member nothing sends stays unsent.

const GATE = 1121922920;
const CHANNEL = 0x175b82aa;
// by "<bundle>/<type index>" of the member: [seconds after the placement, value]. Entries here are recorded (seen in recordings of
// the original), as is the 0.2 of the other gates those show; the 0.2 of every gate no recording shows is inferred from them.
const SHARED = [[0, 0.2]];
const RAMP = [[0, 0.1], [2, 0.2]];
const RECORDED = {
  "0b2207ec/27": RAMP, // the Venus pocket gate
  "8ea7860a/48": RAMP, // The Undying Mind
  "d50aa1c1/97": RAMP, // and its Taken version
  "e2e79d8e/41": [[0, 1]], // the large gate of Eye of a Gate Lord
  // recordings have these three stand and never send them the channel
  "51804887/95": [],
  "51804887/97": [],
  "ebdaafc6/110": [],
};

export const glowOf = (bundle, typeIndex) => RECORDED[`${(bundle >>> 0).toString(16).padStart(8, "0")}/${typeIndex}`] ?? SHARED;

export class GateGlow {
  constructor(bundles, types) {
    this.types = types;
    this.gates = new Set(); // "bundle:member index"
    for (const { bundle, rows } of bundles) {
      for (const row of rows ?? []) {
        if (row.typeId === types.Actor && row.importIdent === GATE) this.gates.add(`${bundle >>> 0}:${row.typeIndex}`);
      }
    }
    this.writes = new Map(); // member -> behaviours it has had: the client takes one only under a new number
    this.clear();
  }

  // the row is gone from the client: the next one that goes out is lit again
  forget(row) {
    if (row.typeId !== this.types.Actor) return;
    const key = `${row.bundle >>> 0}:${row.typeIndex}`;
    this.lit.delete(key);
    this.queue = this.queue.filter((w) => w.key !== key);
  }

  // a wipe
  clear() {
    this.lit = new Map(); // member -> the incarnation last sent (undefined: the row says none)
    this.queue = [];
  }

  // every change as it goes out (after named_members.mjs has put its incarnation on it); `now` in seconds
  saw(changes, now) {
    for (const { kind, item, state } of changes) {
      if (kind !== "actor") continue;
      const key = `${item.bundle >>> 0}:${item.typeIndex}`;
      if (!this.gates.has(key)) continue;
      if (state.placed === false) this.forget(item);
      else if (state.placed === true && !(this.lit.has(key) && this.lit.get(key) === state.incarnation)) {
        this.forget(item);
        this.lit.set(key, state.incarnation);
        for (const [after, value] of glowOf(item.bundle, item.typeIndex)) this.queue.push({ key, at: now + after, item, value });
      }
    }
  }

  due(now) {
    const out = [];
    this.queue = this.queue.filter((w) => {
      if (w.at > now) return true;
      const number = (this.writes.get(w.key) ?? 0) + 1;
      this.writes.set(w.key, number);
      const incarnation = this.lit.get(w.key);
      out.push({ item: w.item, kind: "actor", state: { placed: true, ...(incarnation ? { incarnation } : {}), behaviour: { incarnation: number, channels: [{ id: CHANNEL, values: [w.value] }] } } });
      return false;
    });
    return out;
  }
}
