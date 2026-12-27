// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox's simulated client (tools/sandbox.mjs): a player on a map who answers what an ActivitySession
// sends the way a client would (PROTOCOL.md), an auto player, and findings. Everything reaches the scripts through
// ActivitySession.handle() and BullShcript's own row actions. No clock and no random numbers: the same input gives
// the same run. Its timings and distances are ours, not the game's, and a finding is an observation of this
// simulation, not proof of anything in game.

import { runSandbox } from "./sandbox.mjs";
import { bossTest, transportTest } from "../tools/strike-gen/carry.mjs";

export const SPEED = 7; // m/s
const DT_ALIVE = 0.3;
const HIT = 1.5; // s per member and player with fight on
const REACH = 40; // m
const USE_RANGE = 4;
const USE_TIME = 3;
const FILM_TIME = 2;
const QUIET = 20;
const STUCK = 90;
const STUCK_TIMED = 300; // while some other timed wait still runs

export const KIND_OF_TYPE = Object.freeze({
  Squad: "squad", Object: "object", TriggerVolume: "volume", PlayerTrigger: "trigger", PlayerMonitor: "monitor",
  Device: "device", Sequence: "sequence", Cinematic: "film", PlayerObjective: "objective",
});
const TYPE_IDS = Object.freeze({ Device: 22, TriggerVolume: 58, PlayerMonitor: 28 });
export const OBJECTIVE_STATES = ["hidden", "incoming", "active", "complete", "failed"];
const WAIT_READS = new Set(["is_triggered", "test_any_inside", "test_all_inside", "was_entered", "get_count", "is_active", "any_objects_are_inside", "is_alive"]);

const hex8 = (n) => (n >>> 0).toString(16).padStart(8, "0");
export const rowKey = (bundle, typeId, typeIndex) => `0x${hex8(bundle)}/${typeId}/${typeIndex}`;
const dist = (a, b) => Math.hypot(a[0] - b[0], a[1] - b[1], (a[2] ?? 0) - (b[2] ?? 0));
const round = (n) => Math.round(n * 10) / 10;

function typeId(session, name) {
  return session.types[name] ?? TYPE_IDS[name];
}

// Every row of the listed kinds, once: [{ key, name, kind, typeId, phase, cells?, members?, row, bundle }].
export function listRows(session) {
  const kinds = new Map(Object.entries(KIND_OF_TYPE).map(([type, kind]) => [typeId(session, type), kind]));
  const phases = (session.activity?.phases ?? []).map((p) => p.name);
  const actor = typeId(session, "Actor");
  const out = [];
  const seen = new Set();
  for (const tag of session.bundles) {
    const members = tag.rows.filter((r) => r.typeId === actor && r.name?.includes("__"));
    for (const row of tag.rows) {
      const kind = kinds.get(row.typeId);
      if (!kind || row.aliasOf) continue;
      const key = rowKey(tag.bundle, row.typeId, row.typeIndex);
      if (seen.has(key)) continue;
      seen.add(key);
      const name = row.name ?? `0x${hex8(row.nameHash)}`;
      const entry = { key, name, kind, typeId: row.typeId, phase: phases.find((p) => name.startsWith(`${p}.`)) ?? null, bundle: tag.bundle >>> 0, row };
      if (kind === "squad") {
        if (row.cells) entry.cells = row.cells.map(Number);
        const own = members.filter((m) => m.name.startsWith(`${name}__`));
        if (own.length > 0) {
          entry.members = own.map((m) => m.name.slice(name.length + 2));
          entry.memberItems = own.map((m) => ({ bundle: entry.bundle, typeIndex: m.typeIndex, squad: key, generation: 1 }));
        }
      }
      out.push(entry);
    }
  }
  return out;
}

// ---- Walk map -----------------------------------------------------------------------------------------------

// A* over the mesh's triangles (two are neighbours when they share an edge). path(a, b) -> points after `a`, ending
// at b; null when the mesh does not join them; [b] without a mesh or where a or b lies more than 15 m off it.
export function walkMap(meshes) {
  const nodes = [];
  const edges = new Map();
  for (const mesh of meshes ?? []) {
    const { verts, tris } = mesh;
    const at = (i) => [verts[3 * i], verts[3 * i + 1], verts[3 * i + 2]];
    for (let t = 0; t + 2 < tris.length; t += 3) {
      const p = [at(tris[t]), at(tris[t + 1]), at(tris[t + 2])];
      const node = { c: [0, 1, 2].map((k) => (p[0][k] + p[1][k] + p[2][k]) / 3), next: [] };
      nodes.push(node);
      const ids = p.map((v) => v.map((x) => Math.round(x * 10)).join(","));
      for (let e = 0; e < 3; e++) {
        const id = [ids[e], ids[(e + 1) % 3]].sort().join("|");
        const other = edges.get(id);
        if (other === undefined) edges.set(id, { node, mid: [0, 1, 2].map((k) => (p[e][k] + p[(e + 1) % 3][k]) / 2) });
        else if (other.node !== node) {
          node.next.push(other.node);
          other.node.next.push(node);
          other.shared = true;
        }
      }
    }
  }
  // The map has no jumps or drops. From an open edge the player jumps (up to 3 m up, 6 m across) or drops (any
  // height, within 3 m).
  const rim = new Map();
  const square = (p) => `${Math.floor(p[0] / 6)},${Math.floor(p[1] / 6)}`;
  for (const edge of edges.values()) {
    if (edge.shared) continue;
    const id = square(edge.mid);
    if (!rim.has(id)) rim.set(id, []);
    rim.get(id).push(edge);
  }
  for (const edge of [...rim.values()].flat()) {
    const [x, y] = [Math.floor(edge.mid[0] / 6), Math.floor(edge.mid[1] / 6)];
    for (let i = x - 1; i <= x + 1; i++) {
      for (let j = y - 1; j <= y + 1; j++) {
        for (const other of rim.get(`${i},${j}`) ?? []) {
          const across = Math.hypot(other.mid[0] - edge.mid[0], other.mid[1] - edge.mid[1]);
          const up = other.mid[2] - edge.mid[2];
          if (other.node !== edge.node && ((across <= 6 && up <= 3 && up >= -3) || (across <= 3 && up < 0))) edge.node.next.push(other.node);
        }
      }
    }
  }
  const CELL = 15;
  const grid = new Map();
  for (const n of nodes) {
    const id = `${Math.floor(n.c[0] / CELL)},${Math.floor(n.c[1] / CELL)}`;
    if (!grid.has(id)) grid.set(id, []);
    grid.get(id).push(n);
  }
  const nearest = (p) => {
    let best;
    let d = CELL;
    const [x, y] = [Math.floor(p[0] / CELL), Math.floor(p[1] / CELL)];
    for (let i = x - 1; i <= x + 1; i++) {
      for (let j = y - 1; j <= y + 1; j++) {
        for (const n of grid.get(`${i},${j}`) ?? []) {
          const here = dist(n.c, p);
          if (here < d) [best, d] = [n, here];
        }
      }
    }
    return best;
  };
  return {
    size: nodes.length,
    path(a, b) {
      const from = nodes.length ? nearest(a) : undefined;
      const to = from && nearest(b);
      if (!to) return [b];
      const cost = new Map([[from, 0]]);
      const came = new Map();
      const open = [[dist(from.c, to.c), from]]; // binary heap on [estimate, node]
      const push = (item) => {
        let i = open.push(item) - 1;
        for (let up = (i - 1) >> 1; i > 0 && open[up][0] > item[0]; i = up, up = (i - 1) >> 1) open[i] = open[up];
        open[i] = item;
      };
      const pop = () => {
        const top = open[0];
        const last = open.pop();
        if (open.length > 0) {
          let i = 0;
          for (let c = 1; c < open.length; c = 2 * i + 1) {
            if (c + 1 < open.length && open[c + 1][0] < open[c][0]) c++;
            if (open[c][0] >= last[0]) break;
            open[i] = open[c];
            i = c;
          }
          open[i] = last;
        }
        return top;
      };
      const done = new Set();
      while (open.length > 0) {
        const [, node] = pop();
        if (node === to) {
          const points = [b];
          for (let n = came.get(to); n && n !== from; n = came.get(n)) points.unshift(n.c);
          return points;
        }
        if (done.has(node)) continue;
        done.add(node);
        for (const next of node.next) {
          const g = cost.get(node) + dist(node.c, next.c);
          if (g < (cost.get(next) ?? Infinity)) {
            cost.set(next, g);
            came.set(next, node);
            push([g + dist(next.c, to.c), next]);
          }
        }
      }
      return null;
    },
  };
}

export function inBox(box, p) {
  const [cx, cy, cz] = box.c;
  const [hx, hy, hz] = box.h;
  if (p[2] !== undefined && Math.abs(p[2] - cz) > hz + 1.5) return false;
  if (box.poly?.length > 2) {
    let inside = false;
    for (let i = 0, j = box.poly.length - 1; i < box.poly.length; j = i++) {
      const [xi, yi] = box.poly[i];
      const [xj, yj] = box.poly[j];
      if (yi > p[1] !== yj > p[1] && p[0] < ((xj - xi) * (p[1] - yi)) / (yj - yi) + xi) inside = !inside;
    }
    return inside;
  }
  const a = (-(box.yaw ?? 0) * Math.PI) / 180;
  const dx = p[0] - cx;
  const dy = p[1] - cy;
  return Math.abs(dx * Math.cos(a) - dy * Math.sin(a)) <= hx && Math.abs(dx * Math.sin(a) + dy * Math.cos(a)) <= hy;
}

// ---- The client ---------------------------------------------------------------------------------------------

// options: { map (the world's map file, or none), slices (the content export's), fight, auto, party, onEvent(event) }.
export class SimClient {
  constructor(session, options = {}) {
    this.session = session;
    this.map = options.map;
    this.slices = options.slices ?? [];
    this.fight = options.fight ?? true;
    this.auto = options.auto ?? false;
    this.onEvent = options.onEvent ?? (() => {});
    this.hz = session.tickHz;
    this.tickNo = 0;
    this.rows = new Map(listRows(session).map((r) => [r.key, r]));
    this.walk = walkMap(this.map?.mesh);
    this.isBoss = bossTest();
    this.isTransport = transportTest();
    this.party = Math.max(1, options.party ?? 1);
    this.pos = [...(this.map?.spawns?.[0]?.p ?? [0, 0, 0])];
    this.path = [];
    this.phase = -1;
    this.outcome = undefined;
    this.findings = [];
    this.timeline = [];
    this.scheduled = [];
    this.squads = new Map(); // key -> { want, alive, state, epoch, step, token }
    this.actors = new Map(); // actor row key -> { bundle, typeIndex, squad, generation }
    this.state = new Map(); // row key -> what the page shows of it (and what the physics reads)
    this.seen = new Map(); // row key -> the last change's state as text
    this.reads = new Map(); // row key -> { t, method }
    this.waits = [];
    this.waitSince = new Map();
    this.progressAt = 0;
    this.quietFrom = 0;
    this.twins = new Map();
    this.found = new Set();
    this.visited = new Set();
    this.been = new Set(); // every target ever walked to
    this.walked = 0;
    this.steps = new Map();
    this.since = new Map(); // monitor row key -> when the auto player first saw it asked about
    this.held = new Set(); // monitors held by hand (or by a split party): the player's own place does not change them
    this.usedConsoles = new Set(); // used since the script last touched them: the auto player leaves those alone
    this.unreached = new Set();
    this.target = undefined;
    this.areaSet = undefined;
    this.markerSince = 0;
    this.restore = this.watchReads();
  }

  get t() {
    return this.tickNo / this.hz;
  }

  // Which rows the scripts ask about: what they wait on (as mission-player.mjs watches monitors).
  watchReads() {
    const proto = this.session.bs?.BoundInstance?.prototype;
    if (!proto) return () => {};
    const prior = proto.invoke;
    const client = this;
    proto.invoke = function (invocation) {
      const value = prior.call(this, invocation);
      const row = this.row;
      if (row && WAIT_READS.has(invocation.method)) {
        client.reads.set(rowKey(row.bundle, row.typeId, row.typeIndex), { t: client.t, method: invocation.method });
      }
      return value;
    };
    return () => {
      proto.invoke = prior;
    };
  }

  close() {
    this.restore();
  }

  note(text) {
    this.timeline.push({ t: round(this.t), text });
    this.onEvent({ type: "log", t: round(this.t), text });
  }

  input(msg) {
    this.observe(this.session.handle(msg));
  }

  start(phaseIndex) {
    this.input({ type: "start" });
    if (phaseIndex !== undefined && phaseIndex !== this.session.runtime.phaseIndex) this.input({ type: "sandbox", args: ["phase", String(phaseIndex)] });
    for (let i = 0; i < this.party; i++) this.input({ type: "player_spawned", key: String(i) });
  }

  later(seconds, run) {
    this.scheduled.push({ at: this.tickNo + Math.max(1, Math.round(seconds * this.hz)), run });
  }

  // ---- What the session says --------------------------------------------------------------------------------

  observe(out) {
    for (const m of out) {
      if (m.type === "phase") this.entered(m);
      else if (m.type === "ready") this.unresolved = m.unresolved;
      else if (m.type === "rows") {
        // Members first: a squad of named members only is as large as its members.
        for (const change of [...m.changes].sort((a, b) => (b.kind === "actor") - (a.kind === "actor"))) this.changed(change);
      } else if (m.type === "rows_cleared") {
        for (const item of m.items) this.cleared(item);
      } else if (m.type === "activity_complete") this.end("complete");
      else if (m.type === "ended") this.end("ended");
      else if (m.type === "error") this.note(`error: ${m.text}`);
      else if (m.type === "log" && (m.text.startsWith("sandbox: ") || m.missing)) this.note(m.text);
      else if (m.type === "log" && m.text.includes("draft-step ")) this.draftStep = /draft-step (s\d+)/.exec(m.text)?.[1];
    }
  }

  end(outcome) {
    if (this.outcome) return;
    this.outcome = outcome;
    this.note(`the mission ${outcome === "complete" ? "completed" : "ended"}`);
    this.onEvent({ type: "end", t: round(this.t), outcome });
  }

  entered(m) {
    if (this.phase >= 0 && m.index !== this.phase) this.leftovers();
    this.phase = m.index;
    this.progressAt = this.markerSince = this.t;
    this.visited.clear();
    this.held.clear();
    this.note(`step ${m.index}: ${m.name}`);
    this.onEvent({ type: "step", t: round(this.t), index: m.index, name: m.name });
    const set = this.slices.find((s) => s.region_hash === m.slice_hash);
    if (set) this.areas(set.bundles, set.slice_set);
  }

  areas(bundles, set) {
    if (set !== undefined) this.areaSet = set;
    this.input({ type: "active_bundles", bundles });
  }

  show(key, state) {
    this.state.set(key, state);
    this.onEvent({ type: "row", t: round(this.t), key, kind: this.rows.get(key)?.kind, state });
  }

  changed(change) {
    const { item, kind, state: s = {} } = change;
    const key = rowKey(item.bundle, item.typeId, item.typeIndex);
    const text = JSON.stringify(s);
    if (this.seen.get(key) === text) return;
    this.seen.set(key, text);
    if (!change.initial) this.progressAt = this.t;
    if (kind === "squad") this.squadChanged(key, item, s);
    else if (kind === "actor") this.actorChanged(key, item, s);
    else if (kind === "object") this.objectChanged(key, item, s);
    else if (kind === "playerTrigger") {
      const had = this.state.get(key);
      // Armed anew: an entry counts again, also for a player who stands in it.
      const again = !had || had.at !== s.armedAt;
      this.show(key, { armed: s.enabled === true, at: s.armedAt, fired: again ? false : had.fired, inside: again ? false : had.inside });
    } else if (kind === "sequence") {
      const playing = Boolean(s.playing);
      const until = playing ? this.t + (this.rows.get(key)?.row.sequenceDurationSeconds || 3) : 0;
      this.show(key, { playing, until });
      if (playing) this.note(`line or sequence: ${this.name(key)}`);
    } else if (kind === "cinematic") {
      const playing = Boolean(s.playing);
      this.show(key, { playing });
      if (playing) {
        this.note(`film: ${this.name(key)}`);
        const stamp = this.seen.get(key);
        this.later(FILM_TIME, () => this.seen.get(key) === stamp && this.filmDone(key));
      }
    } else if (kind === "playerObjective") {
      const ref = s.navPoints?.[0]?.ref;
      const marker = ref ? (this.place(rowKey(ref.bundle, ref.typeId, ref.typeIndex)) ?? null) : null;
      const now = OBJECTIVE_STATES[s.state] ?? "hidden";
      if (this.state.get(key)?.s !== now) this.note(`objective ${now}: ${this.name(key)}`);
      this.show(key, { s: now, marked: Boolean(ref), marker, progress: s.progress });
    }
  }

  name(key) {
    return this.rows.get(key)?.name ?? key;
  }

  place(key) {
    const known = this.map?.rows?.[key];
    return known?.places?.[0]?.p ?? known?.box?.c;
  }

  boxOf(key) {
    const known = this.map?.rows?.[key];
    return known?.box ?? (known?.volume ? this.map.rows[known.volume]?.box : undefined) ?? null;
  }

  // ---- Squads and members -----------------------------------------------------------------------------------

  membersOf(squadKey) {
    const out = [...this.actors.values()].filter((a) => a.squad === squadKey);
    // Members the squad brings with it, which the session never names on their own.
    for (const m of this.rows.get(squadKey)?.memberItems ?? []) {
      if (!out.some((a) => a.typeIndex === m.typeIndex && a.bundle === m.bundle)) out.push(m);
    }
    return out;
  }

  squadChanged(key, item, s) {
    const had = this.squads.get(key) ?? { want: 0, alive: 0, state: "none", bodies: 0, killed: 0, epoch: "", step: this.phase, token: 0 };
    const bodies = s.bodies ?? (s.roster ?? []).reduce((a, b) => a + b, 0);
    const epoch = `${s.placedAt ?? ""}:${s.wave ?? 0}`;
    const squad = { ...had, bodies, killed: s.killed ?? had.killed, epoch };
    this.squads.set(key, squad);
    if (s.placed === false || (bodies === 0 && s.placedAt == null)) {
      if (had.state !== "none") this.setSquad(key, { state: "none", alive: 0, want: 0, token: had.token + 1 });
      return;
    }
    if (squad.killed > had.killed) {
      this.report(key, item, 0, "dead");
      return;
    }
    const again = had.state === "none" || epoch !== had.epoch;
    if (!again && bodies <= had.bodies) return;
    this.stand(key, item, bodies || this.membersOf(key).length);
  }

  // A placement of `want` bodies: they stand a moment later, as a client reports them.
  stand(key, item, want) {
    if (want === 0) return;
    const token = this.squads.get(key).token + 1;
    this.setSquad(key, { state: "placed", want, alive: 0, token, step: this.phase });
    // A transport never falls and nothing waits on it: not reported, as mission-player.mjs does.
    // A member the scripts ask about (a turret) is still reported standing.
    if (this.isTransport(this.rows.get(key)?.row)) {
      this.later(DT_ALIVE, () => this.squads.get(key)?.token === token && this.membersOf(key).forEach((a) => this.member(a, false)));
      return;
    }
    this.later(DT_ALIVE, () => {
      if (this.squads.get(key)?.token !== token) return;
      this.report(key, item, want, "alive");
      for (const a of this.membersOf(key)) this.member(a, false);
      this.nextHit(key, item, token);
    });
  }

  setSquad(key, patch) {
    const squad = { ...this.squads.get(key), ...patch };
    this.squads.set(key, squad);
    this.show(key, { s: squad.state, alive: squad.alive, want: squad.want });
    this.twinCheck(key);
  }

  report(key, item, count, state) {
    this.input({ type: "squad_alive", bundle: item.bundle, type_index: item.typeIndex, count });
    this.progressAt = this.t;
    this.setSquad(key, { alive: count, state });
  }

  member(actor, failed, cookie, pc) {
    this.input({
      type: "actor_state", bundle: actor.bundle, type_index: actor.typeIndex, generation: actor.generation,
      cookie: cookie ?? 0, pc: pc ?? 0, failed,
    });
  }

  actorChanged(key, item, s) {
    if (s.placed === false || s.enabled === false) {
      this.actors.delete(key);
      return;
    }
    const squad = this.session.namedMembers?.squadOf.get(`${item.bundle >>> 0}:${item.typeIndex}`)
      ?? this.session.squadKeyOf?.(item);
    const squadKey = squad === undefined ? undefined : this.squadRowKey(squad);
    const had = this.actors.get(key);
    const actor = { bundle: item.bundle, typeIndex: item.typeIndex, squad: squadKey, generation: s.incarnation ?? had?.generation ?? 1 };
    if (s.placed === undefined && !had && !s.commandScript) return;
    this.actors.set(key, actor);
    const known = this.squads.get(squadKey);
    // Its squad came out placed before it did (a member placed after the squad's own change).
    if (known?.state === "none" && known.bodies === 0 && !known.epoch.startsWith(":")) {
      this.stand(squadKey, { bundle: item.bundle, typeId: typeId(this.session, "Squad"), typeIndex: Number(squadKey.split("/")[2]) }, 1);
    }
    if (known?.state === "alive" && had?.generation !== actor.generation) this.later(DT_ALIVE, () => this.member(actor, false));
    const command = s.commandScript;
    if (command) {
      // The order is reported done, unless the member fell meanwhile: a dead one says nothing.
      this.later(3, () => this.actors.get(key) === actor && this.squads.get(squadKey)?.state !== "dead"
        && this.member(actor, false, command.cookie & 0x7fffffff, command.atoms.length));
    }
  }

  // session keys ("bundle:typeIndex") to ours.
  squadRowKey(sessionKey) {
    const [bundle, typeIndex] = String(sessionKey).split(/[:/]/).map(Number);
    return rowKey(bundle, typeId(this.session, "Squad"), typeIndex);
  }

  near(key) {
    const at = this.place(key);
    return !at || dist(at, this.pos) <= REACH;
  }

  nextHit(key, item, token) {
    this.later(HIT / this.party, () => {
      const squad = this.squads.get(key);
      if (!squad || squad.token !== token || squad.state !== "alive") return;
      if (this.fight && this.near(key)) this.hit(key, item);
      this.nextHit(key, item, token);
    });
  }

  // One member falls (all: the whole squad). A named member goes with the last body; before that its health drops.
  hit(key, item, all = false) {
    const squad = this.squads.get(key);
    if (!squad || (squad.state !== "alive" && squad.state !== "placed")) return;
    const named = this.membersOf(key);
    const health = (a, fraction) => this.input({ type: "actor_health", bundle: a.bundle, type_index: a.typeIndex, fraction });
    if (!all && named.length > 0 && squad.alive === 1 && (squad.health ?? 1) > 0.25) {
      squad.health = (squad.health ?? 1) - 0.25;
      for (const a of named) health(a, squad.health);
      this.progressAt = this.t;
      return;
    }
    const count = all ? 0 : Math.max(0, squad.alive - 1);
    this.input({ type: "incident", name: "kill", key: "0" });
    this.report(key, item, count, count > 0 ? "alive" : "dead");
    if (count === 0) {
      squad.health = undefined;
      for (const a of named) {
        health(a, 0);
        this.member(a, true);
      }
    }
  }

  twinCheck(key) {
    const squad = this.squads.get(key);
    const row = this.rows.get(key)?.row;
    const boss = row && this.isBoss(row) ? Number(row.memberNames[0]) >>> 0 : undefined;
    if (boss === undefined) return;
    for (const [other, o] of this.squads) {
      if (other === key) continue;
      const mine = this.rows.get(other)?.row;
      if (!mine || !this.isBoss(mine) || Number(mine.memberNames[0]) >>> 0 !== boss) continue;
      const pair = [key, other].sort().join(" ");
      const both = squad.state === "alive" && o.state === "alive";
      if (both && !this.twins.has(pair)) this.twins.set(pair, this.t);
      else if (!both && this.twins.has(pair)) this.twinDone(pair);
    }
  }

  twinDone(pair) {
    const names = pair.split(" ").map((k) => this.name(k));
    this.finding("twin", { names, from: round(this.twins.get(pair)), to: round(this.t) }, `${names.join(" and ")} hold the same named boss and were alive together`);
    this.twins.delete(pair);
  }

  cleared(item) {
    const key = rowKey(item.bundle, item.typeId, item.typeIndex);
    this.seen.delete(key);
    this.actors.delete(key);
    const squad = this.squads.get(key);
    if (squad) this.setSquad(key, { state: "none", alive: 0, want: 0, bodies: 0, killed: 0, epoch: "", token: squad.token + 1 });
    else if (this.state.delete(key)) this.onEvent({ type: "row", t: round(this.t), key, kind: this.rows.get(key)?.kind, state: null });
  }

  // ---- Objects, consoles, devices ---------------------------------------------------------------------------

  objectChanged(key, item, s) {
    this.usedConsoles.delete(key);
    const had = this.state.get(key) ?? {};
    const present = s.present === true;
    const usable = present && Boolean(s.interactable && (s.interactable.filter || s.interactable.enabled));
    const position = s.device?.position ?? had.position;
    this.show(key, { present, usable, position, incarnation: s.incarnation });
    if (present && (!had.present || had.incarnation !== s.incarnation)) {
      this.later(DT_ALIVE, () => this.input({ type: "object_alive", bundle: item.bundle, type_index: item.typeIndex, alive: true }));
    }
    if (s.device && had.revision !== s.device.revision) {
      this.state.get(key).revision = s.device.revision;
      this.later(1, () => this.input({ type: "device", bundle: item.bundle, type_index: item.typeIndex, position: s.device.position, position_stamp: s.device.revision }));
    } else if (had.revision !== undefined) this.state.get(key).revision = had.revision;
  }

  use(key) {
    const entry = this.rows.get(key);
    const stamp = this.tickNo + 1;
    this.note(`used ${entry.name}`);
    this.usedConsoles.add(key);
    this.input({ type: "interactable", bundle: entry.bundle, type_index: entry.row.typeIndex, used: true, used_stamp: stamp });
    const ident = entry.row.importIdent ?? entry.row.nameHash;
    this.input({ type: "interaction", names: [ident >>> 0], key: "0" });
  }

  fire(key) {
    const entry = this.rows.get(key);
    const state = { ...this.state.get(key), fired: true };
    this.note(`trigger ${entry.name}`);
    this.input({ type: "trigger", bundle: entry.bundle, type_index: entry.row.typeIndex, key: "0" });
    this.show(key, state);
  }

  monitor(key, count) {
    const entry = this.rows.get(key);
    this.state.set(key, { inside: count });
    this.onEvent({ type: "row", t: round(this.t), key, kind: "monitor", state: { inside: count } });
    const at = { bundle: entry.bundle, type_index: entry.row.typeIndex };
    this.input({ type: "player_monitor", ...at, count });
    this.input({ type: "monitor_all", ...at, all: count >= this.party });
  }

  hold(key, on) {
    if (on) this.held.add(key);
    else this.held.delete(key);
    this.monitor(key, on ? this.party : 0);
  }

  filmDone(key) {
    const entry = this.rows.get(key);
    this.show(key, { playing: false });
    this.input({ type: "cinematic_finished", bundle: entry.bundle, type_index: entry.row.typeIndex });
  }

  // ---- The player --------------------------------------------------------------------------------------------

  go(p) {
    const path = this.walk.path(this.pos, p);
    const length = path?.reduce((sum, q, i) => sum + dist(i ? path[i - 1] : this.pos, q), 0);
    // A way round that is many times the straight line is a gap in the walk map (lifts, jumps), not a walk.
    const useful = path !== null && length <= 4 * dist(this.pos, p) + 60;
    this.path = useful ? path : [];
    return useful;
  }

  put(p) {
    this.pos = [...p];
    this.path = [];
  }

  move() {
    let left = SPEED / this.hz;
    const before = this.pos;
    while (left > 0 && this.path.length > 0) {
      const next = this.path[0];
      const d = dist(this.pos, next);
      if (d <= left) {
        this.pos = [...next];
        this.path.shift();
        left -= d;
      } else {
        this.pos = this.pos.map((v, i) => v + ((next[i] - v) * left) / d);
        left = 0;
      }
    }
    const step = this.perStep(this.phase);
    const moved = dist(before, this.pos);
    step.metres += moved;
    this.walked += moved;
  }

  // Walking distance and time of each mission step.
  perStep(index) {
    let entry = this.steps.get(index);
    if (!entry) this.steps.set(index, (entry = { step: index, name: this.stepName(), from: this.t, to: this.t, metres: 0 }));
    return entry;
  }

  physics() {
    this.placedRows ??= Object.entries(this.map?.rows ?? {}).filter(([key]) => ["trigger", "monitor", "object"].includes(this.rows.get(key)?.kind));
    for (const [key, known] of this.placedRows) {
      const entry = this.rows.get(key);
      if (entry.kind === "trigger" || entry.kind === "monitor") {
        const box = this.boxOf(key);
        const at = box ? null : known.places?.[0]?.p;
        if (!box && !at) continue;
        const inside = box ? inBox(box, this.pos) : dist(at, this.pos) <= USE_RANGE;
        if (entry.kind === "trigger") {
          // The game reports every entry, armed or not (early_triggers.mjs).
          if (inside && !this.state.get(key)?.inside) {
            this.state.set(key, { ...this.state.get(key), inside: true });
            this.fire(key);
          } else if (!inside && this.state.get(key)?.inside) this.state.get(key).inside = false;
        } else if (!this.held.has(key) && inside !== Boolean(this.state.get(key)?.inside)) this.monitor(key, inside ? this.party : 0);
      } else if (entry.kind === "object" && this.state.get(key)?.usable) {
        const state = this.state.get(key);
        const at = this.place(key);
        if (!at || dist(at, this.pos) > USE_RANGE || this.path.length > 0) state.held = 0;
        else if ((state.held = (state.held ?? 0) + 1) === USE_TIME * this.hz) this.use(key);
      }
    }
    // The area the player is in, by the nearest known spawn or placed row (within 30 m).
    if (this.path.length > 0 && this.tickNo % this.hz === 0 && this.slices.length > 0) {
      let best = 30;
      let set;
      for (const s of this.map?.spawns ?? []) {
        const d = dist(s.p, this.pos);
        if (s.set != null && d < best) [best, set] = [d, s.set];
      }
      const slice = set !== this.areaSet && this.slices.find((s) => s.slice_set === set);
      if (slice) this.areas(slice.bundles, set);
    }
  }

  tick() {
    this.tickNo++;
    const moving = this.path.length > 0;
    this.move();
    this.perStep(this.phase).to = this.t;
    // A long first walk somewhere is not standing still.
    if (moving && this.target && !this.been.has(this.target.id)) this.progressAt = this.t;
    if (moving) this.onEvent({ type: "row", t: round(this.t), key: "player", kind: "player", state: { p: this.pos.map(round) } });
    const due = this.scheduled.filter((e) => e.at <= this.tickNo);
    this.scheduled = this.scheduled.filter((e) => e.at > this.tickNo);
    for (const e of due) e.run();
    this.physics();
    this.input({ type: "tick", now: this.tickNo });
    for (const [key, state] of this.state) {
      if (state.playing && state.until && this.t >= state.until) this.show(key, { playing: false, until: 0 });
    }
    if (this.tickNo % this.hz === 0) this.second();
    this.quiet();
    if (this.auto && !this.outcome) this.autoStep();
  }

  // ---- What the scripts wait for -----------------------------------------------------------------------------

  // Rows of a kind the scripts asked about in the last 2 s.
  asked(...kinds) {
    return [...this.reads]
      .filter(([key, r]) => this.t - r.t <= 2 && kinds.includes(this.rows.get(key)?.kind))
      .map(([key]) => key);
  }

  threads() {
    return this.session.runtime.debugSnapshot().threads.filter((t) => t.state !== "dead" && t.waitingOn && t.name !== "carry_clock");
  }

  second() {
    const threads = this.threads();
    const since = new Map();
    this.waits = threads
      .filter((t) => !t.waitingOn.startsWith("until time"))
      .map((t) => {
        const id = `${t.name}\n${t.waitingOn}`;
        since.set(id, this.waitSince.get(id) ?? round(this.t));
        return { thread: t.name, on: t.waitingOn, since: since.get(id) };
      });
    const changed = [...since.keys()].join() !== [...this.waitSince.keys()].join();
    this.waitSince = since;
    if (changed) this.onEvent({ type: "waits", t: round(this.t), waits: this.waits });
    this.noMarker();
    this.farMarker();
    const timed = threads.some((t) => Number(/^until time ([\d.]+)/.exec(t.waitingOn)?.[1]) > this.session.runtime.now);
    const idle = this.t - this.progressAt;
    if (!this.outcome && (this.session.activity?.phases.length ?? 0) > 0 && this.waits.length > 0 && idle >= (timed ? STUCK_TIMED : STUCK)) {
      this.finding("stuck", { step: this.stepName(), waits: this.why(), seconds: Math.round(idle) }, `nothing has moved for ${Math.round(idle)} s in the simulation`, `stuck ${this.phase}`);
    }
  }

  stepName() {
    return this.session.activity?.phases?.[this.phase]?.name ?? String(this.phase);
  }

  // Each waiting thread with what is known of the rows it asks about.
  why() {
    const rows = this.asked("trigger", "monitor", "object");
    const notes = (key) => {
      const out = [];
      if (this.map && !this.place(key) && !this.boxOf(key)) out.push("no known place");
      if (this.unreached.has(key)) out.push("out of reach of the walk map");
      return `${this.name(key)}${out.length ? ` (${out.join(", ")})` : ""}`;
    };
    const squads = [...this.rows.values()].filter((r) => r.kind === "squad");
    return this.waits.map((w) => {
      const about = squads
        .filter((r) => new RegExp(`\\b${r.name.split(".").pop().replace(/\W/g, "\\$&")}\\b`).test(w.on))
        .map((r) => {
          const s = this.squads.get(r.key);
          if (!s || s.state === "none") return `${r.name}: never placed${this.map && !this.place(r.key) ? ", no known place" : ""}`;
          return `${r.name}: ${s.state} ${s.alive}`;
        });
      return { thread: w.thread, on: w.on, rows: [...about, ...rows.map(notes)].slice(0, 8) };
    });
  }

  // The player-side rows a step waits on: triggers armed, monitors asked, consoles open.
  playerWaits() {
    return [
      ...this.asked("trigger"),
      ...this.asked("monitor"),
      ...[...this.state].filter(([k, s]) => s.usable && !this.usedConsoles.has(k)).map(([k]) => k),
    ];
  }

  markers() {
    return [...this.state].filter(([, s]) => (s.s === "active" || s.s === "incoming") && s.marked);
  }

  noMarker() {
    const waiting = [...this.asked("trigger"), ...this.asked("monitor", "object").filter((k) => this.rows.get(k).kind === "monitor" || this.state.get(k)?.usable)];
    if (this.markers().length > 0 || waiting.length === 0) this.markerSince = this.t;
    else if (this.t - this.markerSince >= 10) {
      this.finding("no_marker", { step: this.stepName() }, "the step waits on the player with no objective marker", `no_marker ${this.phase}`);
    }
  }

  farMarker() {
    const centres = [...this.asked("trigger"), ...this.asked("monitor")]
      .map((k) => this.boxOf(k)?.c)
      .filter(Boolean);
    if (centres.length === 0) return;
    for (const [key, s] of this.markers()) {
      if (!s.marker) continue;
      const metres = Math.round(Math.min(...centres.map((c) => dist(c, s.marker))));
      if (metres > REACH) {
        this.finding("far_marker", { objective: this.name(key), metres }, "the marker is far from every volume the step waits on", `far_marker ${key} ${this.phase}`);
      }
    }
  }

  busy() {
    return this.path.length > 0
      || [...this.squads.values()].some((s) => s.state === "alive")
      || [...this.state.values()].some((s) => s.playing);
  }

  quiet(done = false) {
    const busy = done || this.busy();
    if (busy && this.quietFrom !== null && this.t - this.quietFrom > QUIET) {
      if (this.findings.filter((f) => f.finding === "quiet" && f.step === this.stepName()).length < 3) {
        this.finding("quiet", { step: this.stepName(), from: round(this.quietFrom), to: round(this.t) }, "no enemy alive, no line and no walking");
      }
    }
    this.quietFrom = busy ? null : (this.quietFrom ?? this.t);
  }

  leftovers() {
    const squads = [...this.squads]
      .filter(([, s]) => s.step === this.phase && s.state === "alive")
      .map(([key]) => this.name(key));
    if (squads.length > 0) this.finding("leftover", { step: this.stepName(), squads }, "the step ended with enemies of its fight alive");
  }

  finding(kind, fields, text, once) {
    if (once) {
      if (this.found.has(once)) return;
      this.found.add(once);
    }
    const finding = { finding: kind, t: round(this.t), ...fields, text };
    this.findings.push(finding);
    this.note(`finding ${kind}: ${text}`);
  }

  // At the end of a run: what is still open.
  finish() {
    this.quiet(true);
    for (const pair of [...this.twins.keys()]) this.twinDone(pair);
    return this.findings;
  }

  // ---- Auto player ---------------------------------------------------------------------------------------------

  // Where the script needs the player, best first: the objective's marker, what the threads wait on, a live squad.
  targets() {
    const out = [];
    for (const [key, s] of this.markers()) if (s.marker) out.push({ id: `marker ${key}`, key, p: s.marker });
    for (const key of this.playerWaits()) {
      const kind = this.rows.get(key).kind;
      const box = this.boxOf(key);
      out.push({
        id: `wait ${key}`, key, p: box?.c ?? this.place(key),
        act: () => {
          // Still asked about after the party got there: they step out and in again.
          if (kind === "trigger") this.fire(key);
          else if (kind === "monitor" && !this.held.has(key)) {
            this.monitor(key, this.party);
            // With no place to walk away from, the visit ends by itself (as mission-player.mjs does).
            if (!this.boxOf(key) && !this.place(key)) this.later(USE_TIME, () => this.held.has(key) || this.monitor(key, 0));
          }
          else if (this.state.get(key)?.usable) this.use(key);
        },
      });
    }
    // Deposits and relics the script asks about (is_active): used by hand, as the "Use" button does.
    for (const key of this.asked("object", "device")) {
      if (this.reads.get(key).method !== "is_active" || this.state.get(key)?.usable || this.usedConsoles.has(key)) continue;
      out.push({ id: `deposit ${key}`, key, p: this.place(key), act: () => this.use(key) });
    }
    // Things the script asks whether they still stand: shot, with fight on.
    for (const key of this.asked("object")) {
      if (!this.fight || this.reads.get(key).method !== "is_alive" || !this.state.get(key)?.present || this.state.get(key).usable) continue;
      const entry = this.rows.get(key);
      out.push({
        id: `destroy ${key}`, key, p: this.place(key),
        act: () => {
          this.note(`destroyed ${entry.name}`);
          this.input({ type: "object_alive", bundle: entry.bundle, type_index: entry.row.typeIndex, alive: false });
        },
      });
    }
    // "<encounter>.entered()": the bundle of that name is where to go.
    for (const w of this.waits) {
      for (const [, encounter] of w.on.matchAll(/(\w+)\.(?:entered|passed)\(\)/g)) {
        // A binder is named after its bundle, or "bundle_<hex>" where the bundle has no name.
        const hex = /^bundle_([0-9a-f]{8})$/.exec(encounter)?.[1];
        const bundle = (hex ? Number.parseInt(hex, 16) : this.session.api.fnv1(encounter)) >>> 0;
        if (!this.session.bundles.some((b) => b.bundle >>> 0 === bundle)) continue;
        const key = [...this.rows.values()].find((r) => r.bundle === bundle && this.place(r.key))?.key;
        out.push({
          id: `area ${encounter}`, key, p: key && this.place(key),
          act: () => {
            const active = [...(this.session.activeBundles ?? this.session.bundles.map((b) => b.bundle))];
            const slice = this.slices.find((s) => s.bundles.includes(bundle));
            this.areas([...new Set([...active, ...(slice?.bundles ?? []), bundle])]);
          },
        });
      }
    }
    const squads = [...this.squads]
      .filter(([, s]) => s.state === "alive")
      .map(([key]) => ({ id: `squad ${key}`, key, p: this.place(key) }))
      .sort((a, b) => (a.p ? dist(a.p, this.pos) : 0) - (b.p ? dist(b.p, this.pos) : 0));
    return [...out, ...squads];
  }

  autoStep() {
    // Nothing moves and the script asks about several places at once (plates): somebody stands on each.
    const places = this.asked("monitor").filter((k) => !this.held.has(k));
    for (const key of places) if (!this.since.has(key)) this.since.set(key, this.t);
    // Also when the fight goes on around them: a plate asked about for a minute wants somebody to stay.
    if (places.length > 0 && (this.t - this.progressAt > 30 || places.some((k) => this.t - this.since.get(k) > 60))) {
      this.note(`the party splits to hold ${places.map((k) => this.name(k)).join(", ")}`);
      for (const key of places) this.hold(key, true);
      this.progressAt = this.t;
    }
    // Nobody stands on a plate for ever: some waits want it empty again.
    const emptyWanted = () => this.t - this.progressAt > 40 && this.threads().some((t) => /^not .*(occupied|inside)/.test(t.waitingOn));
    if (this.held.size > 0 && (emptyWanted() || [...this.held].some((k) => this.t - (this.since.get(k) ?? this.t) > 150))) {
      for (const key of this.held) this.hold(key, false);
      this.since.clear();
      this.progressAt = this.t;
    }
    if (this.path.length > 0 || this.tickNo % (this.hz / 2) !== 0) return;
    if (this.target) {
      if (this.t < this.target.until) return;
      this.target.act?.();
      this.visited.add(this.target.id);
      this.been.add(this.target.id);
      this.target = undefined;
      return;
    }
    const targets = this.targets();
    let next = targets.find((x) => !this.visited.has(x.id));
    if (!next && targets.length > 0) {
      this.visited.clear();
      next = targets[0];
    }
    if (!next) {
      // Nothing asked for: an armed trigger nobody has tripped.
      if (this.t - this.progressAt < 15 || this.tickNo % (5 * this.hz) !== 0) return;
      const key = [...this.state].find(([k, s]) => s.armed && !s.fired && this.rows.get(k)?.kind === "trigger")?.[0];
      if (key) this.fire(key);
      return;
    }
    if (next.p && !this.entry) {
      this.entry = true;
      const spawns = this.map?.spawns ?? [];
      const nearest = spawns.reduce((best, x) => (!best || dist(x.p, next.p) < dist(best.p, next.p) ? x : best), undefined);
      if (nearest && this.walked === 0) this.put(nearest.p);
    }
    if (next.p && dist(next.p, this.pos) > 1 && !this.go(next.p)) {
      this.unreached.add(next.key);
      this.teleports = (this.teleports ?? 0) + 1;
      this.note(`no walk path to ${this.name(next.key)}: put there`);
      this.put(next.p);
    }
    // A console takes its use time; a squad's fight goes on while the player stands by.
    const walking = this.path.reduce((sum, p, i) => sum + dist(i ? this.path[i - 1] : this.pos, p), 0) / SPEED;
    this.target = { ...next, until: this.t + walking + (next.id.startsWith("squad") ? 4 : USE_TIME + 0.5) };
  }

  // ---- Buttons (POST /api/do) ------------------------------------------------------------------------------------

  act(command) {
    const { do: verb, key } = command;
    const entry = key === undefined ? undefined : this.rows.get(key);
    const need = (...kinds) => {
      if (!entry || !kinds.includes(entry.kind)) throw new Error(`${verb} wants a ${kinds.join(" or ")} row`);
    };
    const action = (name, args = []) => {
      const api = this.session.sandboxApi;
      if (!api) throw new Error("this BullShcript checkout has no row actions");
      api.runRowAction(this.session.runtime, entry.bundle, entry.typeId, entry.row.typeIndex, name, args);
      this.session.collect();
      this.observe(this.session.flush());
    };
    const point = () => {
      const p = command.p;
      if (!Array.isArray(p) || p.length < 2 || p.length > 3 || !p.every(Number.isFinite)) throw new Error(`${verb} wants p: [x,y,z]`);
      return [p[0], p[1], p[2] ?? this.pos[2]];
    };
    const item = entry && { bundle: entry.bundle, typeId: entry.typeId, typeIndex: entry.row.typeIndex };
    switch (verb) {
      case "walk": {
        const p = point();
        if (!this.go(p)) this.note("no walk path there");
        break;
      }
      case "put":
        this.put(point());
        this.onEvent({ type: "row", t: round(this.t), key: "player", kind: "player", state: { p: this.pos.map(round) } });
        break;
      case "phase": {
        if (!Number.isInteger(command.index)) throw new Error("phase wants an index");
        this.input({ type: "sandbox", args: ["phase", String(command.index)] });
        this.outcome = undefined;
        break;
      }
      case "auto":
        this.auto = Boolean(command.on);
        this.target = undefined;
        break;
      case "fight":
        this.fight = Boolean(command.on);
        break;
      case "party": {
        const count = Math.min(12, Math.max(1, Math.trunc(Number(command.count)) || 1));
        for (let i = this.party; i < count; i++) {
          this.input({ type: "player_joined", key: String(i) });
          this.input({ type: "player_spawned", key: String(i) });
        }
        for (let i = count; i < this.party; i++) this.input({ type: "player_left", key: String(i) });
        this.party = count;
        this.input({ type: "players", players: Array.from({ length: count }, (_, i) => ({ key: String(i), ready: true })) });
        break;
      }
      case "wipe": {
        this.note("the party dies");
        const keys = Array.from({ length: this.party }, (_, i) => String(i));
        for (const k of keys) this.input({ type: "player_died", key: k });
        this.later(1, () => {
          if (this.session.hardWipeArmed) this.input({ type: "hard_wipe" });
          for (const k of keys) this.input({ type: "player_spawned", key: k });
        });
        break;
      }
      case "place": {
        need("squad");
        // runSandbox's own place (with its count), over a session that knows only this row.
        const only = Object.create(this.session, { bundles: { value: [{ bundle: entry.bundle, rows: [entry.row] }] } });
        const count = command.count === undefined ? [] : [String(Math.trunc(Number(command.count)))];
        runSandbox(only, ["place", entry.name, ...count]);
        this.session.collect();
        this.observe(this.session.flush());
        break;
      }
      case "kill":
        need("squad");
        this.hit(key, item, true);
        break;
      case "remove":
        need("squad");
        action("remove");
        break;
      case "fire":
        need("trigger", "monitor");
        if (entry.kind === "trigger") this.fire(key);
        else this.hold(key, !this.state.get(key)?.inside);
        break;
      case "use":
        need("object", "device");
        this.use(key);
        break;
      case "device": {
        need("object", "device");
        const position = Number(command.position);
        if (!(position >= 0 && position <= 1)) throw new Error("device wants a position from 0 to 1");
        if (entry.kind === "object") action("set_device_position", [position]);
        else this.input({ type: "device", bundle: entry.bundle, type_index: entry.row.typeIndex, position, position_stamp: this.tickNo });
        break;
      }
      case "sequence":
        need("sequence");
        action("start");
        break;
      case "stop":
        need("sequence");
        action("stop");
        break;
      case "incident": {
        if (!/^\w{1,64}$/.test(command.name ?? "")) throw new Error("incident wants a name");
        this.note(`incident ${command.name}`);
        this.input({ type: "incident", name: command.name, key: "0" });
        break;
      }
      case "film":
        need("film");
        action("start");
        break;
      case "film_done":
        need("film");
        this.filmDone(key);
        break;
      case "objective": {
        need("objective");
        const to = { active: "set_active", complete: "set_complete", clear: "clear" }[command.to];
        if (!to) throw new Error("objective wants to: active, complete or clear");
        action(to);
        break;
      }
      default:
        throw new Error(`unknown command ${verb}`);
    }
  }

  snapshot() {
    return {
      t: round(this.t),
      step: { index: this.phase, name: this.stepName() },
      draftStep: this.draftStep ?? null,
      phases: (this.session.activity?.phases ?? []).map((p) => p.name),
      outcome: this.outcome ?? null,
      player: { p: this.pos.map(round), path: this.path.map((p) => p.map(round)) },
      auto: this.auto,
      fight: this.fight,
      party: this.party,
      rows: Object.fromEntries(this.state),
      waits: this.waits,
      why: this.why(),
      timeline: this.timeline.slice(-200),
      findings: this.findings,
    };
  }

  // The headless run: the auto player until the mission ends, is stuck or runs out of time.
  run(limit) {
    this.auto = true;
    let stuckAt;
    while (!this.outcome && this.t < limit) {
      this.tick();
      const last = this.findings.at(-1);
      if (last?.finding === "stuck") stuckAt ??= { t: this.t, progress: this.progressAt };
      if (stuckAt && this.progressAt !== stuckAt.progress) stuckAt = undefined;
      if (stuckAt && this.t - stuckAt.t >= 60) break;
    }
    this.finish();
    if (!this.outcome && (this.session.activity.phases?.length ?? 0) === 0) return "patrol";
    return this.outcome ?? (stuckAt ? "stuck" : "limit");
  }
}
