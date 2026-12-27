// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// D1_SCRIPTS_STATE=<dir> (off when unset; the sidecar then never loads this file): where a running mission is, as
// <dir>/<activity>.<process id>.json (two instances each have their own), for the mission sandbox's live view. It only listens to what goes into and out of the
// session. Written to a .tmp and renamed, at most twice a second and only when something changed; in between, the
// file's time is touched once a second so a reader can tell a quiet mission from a stopped one. Script names, row keys
// and counts only: nothing about who plays.

import { mkdirSync, readFileSync, renameSync, rmSync, utimesSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { listRows, OBJECTIVE_STATES, rowKey } from "./sandbox_client.mjs";

const EVERY = 500; // ms
// Windows refuses these while somebody has the file open: the next round does it.
const BUSY = new Set(["EPERM", "EBUSY", "EACCES"]);
const TRIES = 20; // failures in a row before it is said
const ACTIVITIES = new URL("../../../ps4/fixtures/56578/scripts/activities.txt", import.meta.url);

// The activity's index, where the server's table has exactly one for this name (the host does not say which it runs).
function indexOf(name) {
  try {
    const hits = readFileSync(ACTIVITIES, "utf8").split(/\r?\n/).map((l) => l.split(/\s+/))
      .filter(([index, activity]) => /^\d+$/.test(index) && activity === name);
    return hits.length === 1 ? Number(hits[0][0]) : null;
  } catch {
    return null;
  }
}

export class LiveState {
  constructor(dir, session, name, say, now = Date.now, rename = renameSync) {
    this.rename = rename;
    this.busy = 0;
    this.session = session;
    this.say = say;
    this.now = now;
    this.world = name;
    this.dir = dir;
    this.path = join(dir, `${name.replace(/\W/g, "_")}.${process.pid}.json`);
    this.activity = indexOf(name);
    this.rows = new Map(listRows(session).map((r) => [r.key, r]));
    this.squads = new Map();
    this.objects = new Map();
    this.triggers = new Map();
    this.monitors = new Map();
    this.objectives = new Map();
    this.since = new Map(); // "thread\nwait" -> unix seconds
    this.written = undefined; // the text last written, without t
    this.wrote = -Infinity;
    this.touched = -Infinity;
    this.failed = false;
  }

  key(msg, type) {
    return rowKey(msg.bundle, this.session.types[type] ?? (type === "PlayerMonitor" ? 28 : 0), msg.type_index);
  }

  named(key, fields) {
    return { key, name: this.rows.get(key)?.name ?? key, ...fields };
  }

  // A message from the host.
  input(msg) {
    this.safely(() => {
      if (msg.type === "squad_alive") {
        const key = this.key(msg, "Squad");
        const squad = this.squads.get(key);
        if (squad) squad.alive = Number(msg.count);
      } else if (msg.type === "player_monitor") this.monitors.set(this.key(msg, "PlayerMonitor"), Number(msg.count));
      else if (msg.type === "trigger") {
        const key = this.key(msg, "PlayerTrigger");
        this.triggers.set(key, { armed: false, ...this.triggers.get(key), fired: true });
      } else if (msg.type === "hard_wipe") this.monitors.clear();
    });
  }

  // A message to the host.
  output(msg) {
    this.safely(() => {
      if (msg.type === "rows") for (const change of msg.changes) this.changed(change);
      else if (msg.type === "rows_cleared") {
        for (const item of msg.items) {
          const key = rowKey(item.bundle, item.typeId, item.typeIndex);
          for (const map of [this.squads, this.objects, this.triggers, this.objectives]) map.delete(key);
        }
      }
    });
  }

  changed({ item, kind, state = {} }) {
    const key = rowKey(item.bundle, item.typeId, item.typeIndex);
    if (kind === "squad") {
      const bodies = state.bodies ?? (state.roster ?? []).reduce((a, b) => a + b, 0);
      if (state.placed === false || (bodies === 0 && state.placedAt == null)) return this.squads.delete(key);
      const had = this.squads.get(key);
      const epoch = `${state.placedAt ?? ""}:${state.wave ?? 0}`;
      this.squads.set(key, {
        epoch, alive: had?.epoch === epoch ? had.alive : 0, task: state.task ?? null,
        placed: bodies || this.rows.get(key)?.memberItems?.length || 0,
      });
    } else if (kind === "object" || kind === "device") {
      const present = state.present === true;
      this.objects.set(key, {
        present, usable: present && Boolean(state.interactable && (state.interactable.filter || state.interactable.enabled)),
        position: state.device?.position ?? this.objects.get(key)?.position ?? null,
      });
    } else if (kind === "playerTrigger") {
      const had = this.triggers.get(key);
      const again = !had || had.at !== state.armedAt;
      this.triggers.set(key, { armed: state.enabled === true, at: state.armedAt, fired: again ? false : had.fired });
    } else if (kind === "playerObjective") {
      // The sidecar has no positions (the content export carries none), so no marker: only the row it stands on.
      const ref = state.navPoints?.[0]?.ref;
      this.objectives.set(key, { state: OBJECTIVE_STATES[state.state] ?? "hidden", marker: null, markerKey: ref ? rowKey(ref.bundle, ref.typeId, ref.typeIndex) : null });
    }
    return undefined;
  }

  snapshot() {
    const { runtime } = this.session;
    const since = new Map();
    const waits = runtime.debugSnapshot().threads
      .filter((t) => t.state !== "dead" && t.waitingOn && t.name !== "carry_clock" && !t.waitingOn.startsWith("until time"))
      .map((t) => {
        const id = `${t.name}\n${t.waitingOn}`;
        since.set(id, this.since.get(id) ?? Math.floor(this.now() / 1000));
        return { thread: t.name, on: t.waitingOn, since: since.get(id) };
      });
    this.since = since;
    const list = (map, make) => [...map].map(([key, value]) => make(key, value));
    return {
      activity: this.activity,
      world: this.world,
      phase: { index: runtime.phaseIndex, name: this.session.activity.phases[runtime.phaseIndex]?.name ?? null },
      waits,
      squads: list(this.squads, (key, s) => this.named(key, { placed: s.placed, alive: s.alive, task: s.task })),
      objects: list(this.objects, (key, o) => this.named(key, o)),
      triggers: list(this.triggers, (key, t) => this.named(key, { armed: t.armed, fired: Boolean(t.fired) })),
      monitors: list(this.monitors, (key, count) => this.named(key, { count })),
      objectives: list(this.objectives, (key, o) => this.named(key, o)),
      // Members by their place in the roster; the sidecar is told neither a member's area nor where he stands.
      players: this.session.playerList().map((_, member) => ({ member, area: null, p: null })),
    };
  }

  // After each host message (ticks come ten times a second).
  flush() {
    const at = this.now();
    if (at - this.wrote < EVERY) return;
    this.safely(() => {
      const state = this.snapshot();
      const text = JSON.stringify(state);
      if (text !== this.written) {
        mkdirSync(this.dir, { recursive: true });
        const tmp = `${this.path}.tmp`;
        writeFileSync(tmp, JSON.stringify({ v: 1, t: at, ...state }));
        try {
          this.rename(tmp, this.path);
          this.busy = 0;
        } catch (error) {
          rmSync(tmp, { force: true });
          throw error;
        }
        this.written = text;
        this.wrote = this.touched = at;
      } else if (at - this.touched >= 2 * EVERY) {
        utimesSync(this.path, new Date(at), new Date(at));
        this.touched = at;
      }
    });
  }

  // Nothing here may stop the mission: the first failure is said once.
  safely(run) {
    try {
      run();
    } catch (error) {
      // a reader has it open for a moment; a folder that stays refused is said
      if (BUSY.has(error.code) && ++this.busy < TRIES) return;
      if (!this.failed) this.say(`D1_SCRIPTS_STATE: the state file could not be written (${error.code ?? error.message}); this is said once`);
      this.failed = true;
    }
  }
}
