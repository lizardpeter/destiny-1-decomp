// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What the client reports of a row beyond what BullShcript keeps, and the
// verbs that read it (PROTOCOL.md: squad_at_area, squad_engaged, hop_on,
// object_held, monitor_all). The activity host sends these only behind its own knobs
// (D1_AH_SCRIPTS_SQUAD_GENERATION, D1_AH_SCRIPTS_HOP_ONS,
// D1_AH_SCRIPTS_OBJECT_STATES), and starts the sidecar of an activity that is not in
// D1_AH_SCRIPTS_ROWS_ACTIVITIES with all of them empty. With none of them (rowsOn)
// a session keeps nothing of this file: no verb of it is installed, and every row and
// every verb is BullShcript's as before, but for installZoneVerbs, in every activity: a trigger
// group bound to a volume, a hop-on, and the filter it reads.
//
//   <squad>.count_at_firing_area()  how many stand at the firing area of the squad's task
//   <squad>.is_engaged()            a member has seen somebody
//   <squad>.is_fighting()           the squad's own state is the one it has while it fights (squad_state 3)
//   <hop_on>.is_active()            the effect is on something
//   <object>.is_held()              somebody carries it
//   <player_monitor>.test_all_inside()   every player stands in its volume
//   <safe_zone>.count_inside()           how many of what its filter names stand in its volume
//
// And of a named member two flags the client hands on to the unit together, once the second is the script's (56578 0x1be41b;
// 8 goes first, 16 second). What they do there is not known: the live host used them for the great ones of a raid only.
//
//   <squad_member>.set_control_flag(8 or 16, on)
//
// A named member's unit tells of the events its own behaviour plays (56578 0x1bf820), of up to four its row asks for by name: a
// boss whose weak spot was shot at for long enough. Asked for again, an event counts anew.
//
//   <squad_member>.listen_for_event(name)     <squad_member>.event_has_come(name)
//   <squad_member>.stop_listening(name)
//
// And what is left (0 to 1) of its second health (56578 0x808005D9 +0x40): a shield's, or that of a boss' part which can be hurt
// by itself. 1 as long as nothing is known of it.
//
//   <squad_member>.get_shield_fraction()
//
// A named member that stood and then reported no unit is dead, and so is a squad of nothing but such members
// (<squad_member>.is_alive(), <squad>.alive_count()). BullShcript asks the kill incidents first when a squad's row carries
// an identifier, and several rows can share one (the twelve patrols of one encounter): a kill that is credited to none
// of them left the dead member standing for the scripts.
//
// And two targets the client knows (56578 types 0x80800E32 and 0x808008F2) that BullShcript has no verb for:
//
//   <hop_on>.set_all_players()      the hop-on goes on every player, once, with no filter (clear_filter() ends it)
//   <hop_on>.keep_all_players()     the same, and it is put back on whoever has it not (a zone's effect)
//   <object_filter>.add_all_players()
//
// More of the filter's predicates, and a target of the hop-on's (56578 types 0x80800623, 0x8080046E with its bool, 0x80800D04):
//
//   <object_filter>.add_status(name)         everything that carries that status (a name or a "0x…" hash)
//   <object_filter>.leave_out_status(name)   not who carries it, of those the filter names so far
//   <object_filter>.leave_out(volume)        not who stands in that volume, of those the filter names so far
//   <object_filter>.keep_in(volume)          only who stands in that volume, of those the filter names so far
//   <hop_on>.set_volume(volume)              the effect goes on whoever stands in the volume (clear_filter() ends it)
//
// And the hop-on's own bool (0x8080065C +0): set, the client puts the effect on what the filter names once, when the
// row changes, and leaves it off once something takes it off (a boss's shield that can be broken); clear, as
// set_filter() leaves it, it puts it back on every few updates.
//
//   <hop_on>.set_filter_once(filter)
//
// Three rows carry a field BullShcript's state leaves out: a trigger group its bound volume (0x8080040E +0: with none
// the group switches nothing), and a performance a second name beside its cue (0x80800538 +4, a boss's state machine
// runs its cue over another performance). stop_performance() ends one.
//
//   <performance>.start_performance(name, over)
//   <performance>.stop_performance()
//
// And a cue into a performance: the one that runs, or the one it names (the client keeps four of them).
//
//   <performance>.cue_performance(cue)     <performance>.cue_performance(cue, name)
//
// An object somebody can pick up and carry says so itself, with an empty command beside its others (0x8080063A); BullShcript
// has no verb for it. Before the object is made:
//
//   <object>.make_carryable()
//
// And the marker it has over it on the screen (0x80802BA1), which the live host moved by hand: hidden while a relic lies in its
// place, shown once somebody carries it. `which` is the marker's number.
//
//   <object>.show_marker(which)     <object>.hide_marker(which)
//
// The timer over an object (objective_timer) while it runs or stands: more time, on top of what is left and of the whole its bar
// is drawn over, or no more than so much left of it, the whole as it was.
//
//   <objective_timer>.add_time(seconds)     <objective_timer>.cut_to(seconds)
//
// So many more bodies for a squad, on top of all it was given: one after the other out of a portal.
//
//   <squad>.reinforce(count)
//
// And a device that is at its position at once instead of moving there: the second value of the position's channel
// (0x8080279A), which set_device_position() leaves clear.
//
//   <object>.snap_device_position(position)
//
// A device's power, its first channel (the second is left at rest): 1 = the object is there, 0 = hidden. That reading of
// the channel is inferred from a recording. For an object that has been made.
//
//   <object>.set_device_power(value)
//
// A member of a script finds its row by its name: in the script's own bundle, then in any other. A list is looked for last, so
// one whose name another bundle has for a single row ("sq_visage" there, "sq_visage[0]" here) gets that bundle's row. The
// script then names its row itself, by bundle and name, for a member that has no row of its own name:
//
//   <any member>.import_only_bind_row(bundle, name)
//
// Where the party comes back after a wipe, by the name the game's own spawn points have:
//
//   <lifetime>.set_respawn_point(slice_set, name)     <lifetime>.clear_respawn_point()
//   <lifetime>.set_quarantine(slice_set, volume, name)  <lifetime>.clear_quarantine()

// A squad's value carries up to six temperaments in build 56578 (0x8080071E: the count at +0x10, u32s up to +0x2C).
// BullShcript stops at the four of its own build; the fifth and the sixth are added here.
const TEMPERAMENTS_56578 = 6;
const TEMPERAMENTS_BULLSHCRIPT = 4;

// A squad's bodies over its cells, as the content has them (largest remainder, the earlier cell on a tie). BullShcript
// does this for a squad whose script names the counts (@member_counts) and gives the sum alone for every other one; a sum
// alone goes out as bodies of the first cell, so of one kind.
export function overCells(cells, bodies) {
  const total = cells.reduce((sum, n) => sum + n, 0);
  if (total === 0) return cells.map((_, i) => (i === 0 ? bodies : 0));
  const exact = cells.map((n) => (bodies * n) / total);
  const out = exact.map(Math.floor);
  const order = exact.map((n, cell) => ({ cell, rest: n - Math.floor(n) })).sort((a, b) => b.rest - a.rest || a.cell - b.cell);
  for (let left = bodies - out.reduce((sum, n) => sum + n, 0), i = 0; left > 0; left--, i++) out[order[i].cell] += 1;
  return out;
}

// A squad's change as it goes out, in every activity (D1_AH_SCRIPTS_SQUAD_CELLS). cells: the bodies each cell has in the
// content, for a squad with more than one. Nobody is said for every cell as well: the client copies only the cells it is sent
// (56578 0x103792) and keeps what the others were asked for, so a killed squad came back with one of each other kind.
export function splitSquad(change, cells) {
  const { bodies, roster } = change.state ?? {};
  return cells && bodies >= 0 && bodies !== null && roster === undefined ? { ...change, state: { ...change.state, roster: overCells(cells, bodies) } } : change;
}

// Whether any of the settings that D1_AH_SCRIPTS_ROWS_ACTIVITIES keeps to its activities is on in this one.
export const rowsOn = () =>
  ["SQUAD_GENERATION", "HOP_ONS", "OBJECT_STATES", "CARRIERS"].some((k) => process.env[`D1_AH_SCRIPTS_${k}`] === "1");

import { comeAndGo } from "./named_members.mjs";

const byWriter = new WeakMap();
const installed = new WeakSet();

export class RowReports {
  // named: which squad a named member is of (named_members.mjs), when the session keeps that.
  constructor(runtime, types, itemKey, named, bundles = []) {
    this.runtime = runtime;
    this.bundles = bundles;
    // The members that were given their row by import_only_bind_row().
    this.boundHere = new Set();
    this.types = types;
    this.itemKey = itemKey;
    this.named = named;
    // Never cleared: the client takes a power only with a counter above the one it holds.
    this.powerStamps = new Map();
    this.clear();
    byWriter.set(runtime.writer, this);
  }

  clear() {
    // Per object, its last change as the scripts said it (without what is added here) and the power told of the object made then.
    this.objects = new Map();
    this.power = new Map();
    this.atArea = new Map();
    this.engaged = new Map();
    // The state byte of a squad's record (squad_state): 3 while it fights, 1 once none of it is left.
    this.states = new Map();
    this.hopOns = new Map();
    this.held = new Map();
    this.all = new Map();
    this.carryable = new Set();
    this.snapped = new Set();
    this.markers = new Map();
    // The timer handles over the objects: the whole of one's time is only in its handle.
    this.clocks = new Map();
    // Named members: true while one stands, false once it stopped.
    this.members = new Map();
    this.performances = new Map();
    // Named members: the events their rows ask for, and what the client last said of them.
    this.events = new Map();
    this.eventsHeard = new Map();
    this.shields = new Map();
    // Per squad, what its last state said of its placement.
    this.placements = new Map();
    this.incarnations = new Map();
  }

  forget(row) {
    const key = this.itemKey(row.bundle, row.typeIndex);
    for (const map of [this.atArea, this.engaged, this.states, this.hopOns, this.held, this.all, this.members, this.placements, this.incarnations, this.carryable, this.snapped, this.markers, this.objects, this.power, this.clocks]) map.delete(key);
  }

  // A change as it goes out. An object: what can be carried has its command first, and a device that is to be at its
  // position at once has its own in place of the one that moves it there. The lifetime: where the party comes back.
  outgoing(change) {
    if (change.kind === "lifetime") {
      this.lifetime = change;
      if (this.respawnPoint === undefined && this.quarantine === undefined) return change;
      const said = { respawnPoint: this.respawnPoint, quarantine: this.quarantine };
      return { ...change, state: { ...change.state, ...Object.fromEntries(Object.entries(said).filter(([, v]) => v !== undefined)) } };
    }
    if (change.kind === "actor") {
      const events = this.events.get(this.itemKey(change.item.bundle, change.item.typeIndex));
      return events ? { ...change, state: { ...change.state, events: events.map(({ name, count }) => ({ name, count })) } } : change;
    }
    if (change.kind !== "object") return change;
    const key = this.itemKey(change.item.bundle, change.item.typeIndex);
    this.objects.set(key, change);
    if (!change.state?.present) return change;
    const commands = this.carryable.has(key) ? [{ carry: true }] : [];
    const { device } = change.state;
    const snap = device && this.snapped.has(key);
    const power = this.power.get(key);
    const powered = power !== undefined && power.incarnation === change.state.incarnation;
    if (snap || powered) {
      // One device command says both: the client would take a second one for the position too.
      const first = powered ? [power.stamp, 0, power.value] : [0, 0, 1];
      const position = device ? [device.revision, snap ? 1 : 0, device.position] : [0, 0, 0];
      commands.push({ device: { channels: [first, [0, 0, 0], position] } });
    }
    if (this.markers.has(key)) commands.push({ marker: this.markers.get(key) });
    const total = this.clocks.get(key)?.sequence.timer?.duration;
    if (total > 0 && change.state.objectTimer?.active) {
      change = { ...change, state: { ...change.state, objectTimer: { ...change.state.objectTimer, total } } };
    }
    if (commands.length === 0) return change;
    return { ...change, state: { ...change.state, commands: [...commands, ...(change.state.commands ?? [])] } };
  }

  // set_device_power(): the object's last change goes out again with it. The counter only goes up.
  setPower(self, value) {
    const key = this.itemKey(self.row.bundle, self.row.typeIndex);
    const last = this.objects.get(key);
    if (!last?.state?.present) {
      self.writer.note(`${self.path}:set_device_power() (not made)`);
      return;
    }
    const stamp = (this.powerStamps.get(key) ?? 0) + 1;
    this.powerStamps.set(key, stamp);
    this.power.set(key, { incarnation: last.state.incarnation, stamp, value });
    self.writer.send(last);
  }

  // A timer that starts in the tick its object is made: the runtime holds back what belongs to a new object for a tick and
  // then sends it again for a device or a use, not for a timer alone (a sack that swells as it appears). That goes out here.
  lateTimers() {
    for (const [key, self] of this.clocks) {
      const last = this.objects.get(key)?.state;
      const own = self.context?.objectStates?.get(`${self.row.bundle}:${self.row.typeId}:${self.row.typeIndex}`);
      if (!last?.present || last.objectTimer || !own?.present || own.componentsHeld || !own.objectTimer?.active) continue;
      if (last.incarnation !== own.incarnation) continue;
      self.writer.set(self.row, { kind: "object", state: { ...last, objectTimer: own.objectTimer } }, "object timer, a tick after its object");
    }
  }

  rowNamed(bundle, name) {
    const row = this.bundles.find((b) => b.bundle >>> 0 === bundle >>> 0)?.rows.find((r) => r.name === name);
    return row && { bundle: bundle >>> 0, name, typeId: row.typeId, typeIndex: row.typeIndex };
  }

  // The keys of a squad's named members, if it has no other bodies.
  membersOf(row) {
    const squad = this.named?.squads.get(`${row.bundle >>> 0}:${row.typeIndex}`);
    if (!squad || squad.members.length === 0 || squad.cells > squad.members.length) return [];
    return squad.members.map((index) => this.itemKey(row.bundle, index));
  }

  // A named member's own report: it has a unit, or it has none any more.
  member(row, stands) {
    const key = this.itemKey(row.bundle, row.typeIndex);
    if (stands) this.members.set(key, true);
    else if (this.members.has(key)) this.members.set(key, false);
  }

  // A squad the client starts anew (killed, removed, placed again, a new wave) or an object made again: what was
  // reported of the one before says nothing of this one. A squad that is only refilled keeps its reports.
  changed(change) {
    const key = this.itemKey(change.item.bundle, change.item.typeIndex);
    const state = change.state ?? {};
    if (change.kind === "squad") {
      const now = { wave: state.wave ?? 0, killed: state.killed ?? 0, bodies: state.bodies ?? 0 };
      const last = this.placements.get(key);
      this.placements.set(key, now);
      const anew = last && (now.wave > last.wave || now.killed > last.killed || now.bodies < last.bodies || (last.bodies === 0 && now.bodies > 0));
      if (anew) for (const member of this.membersOf(change.item)) this.members.delete(member);
      if (anew) this.states.delete(key);
      if (!anew || !this.atArea.has(key)) return;
      this.atArea.set(key, 0);
      this.engaged.set(key, false);
      const record = this.runtime.world.at(key);
      if (record) {
        delete record.squadAlive;
        delete record.tally;
      }
    } else if (change.kind === "actor") {
      const now = state.placed === false ? undefined : (state.incarnation ?? 1);
      if (this.incarnations.has(key) && this.incarnations.get(key) !== now) this.members.delete(key);
      this.incarnations.set(key, now);
    } else if (change.kind === "object" && state.incarnation !== this.incarnations.get(key)) {
      this.incarnations.set(key, state.incarnation);
      this.held.delete(key);
      const record = this.runtime.world.at(key);
      if (record) delete record.objectAlive;
    }
  }

  // One host message; false if it is none of these.
  take(msg, row) {
    const key = this.itemKey(row.bundle, row.typeIndex);
    switch (msg.type) {
      case "squad_at_area":
        this.atArea.set(key, Number(msg.count));
        return true;
      case "squad_engaged":
        this.engaged.set(key, Boolean(msg.engaged));
        return true;
      case "squad_state":
        this.states.set(key, Number(msg.state));
        return true;
      case "actor_shield":
        this.shields.set(key, Number(msg.fraction));
        return true;
      case "actor_events":
        this.eventsHeard.set(key, { counts: [...(msg.counts ?? [])], fired: Number(msg.fired ?? 0) });
        return true;
      case "hop_on":
        this.hopOns.set(key, Boolean(msg.active));
        return true;
      case "object_held":
        this.held.set(key, msg.held ? (msg.key ?? true) : undefined);
        return true;
      case "monitor_all":
        this.all.set(key, Boolean(msg.all));
        return true;
      default:
        return false;
    }
  }

  // The event has come, and for the number the row has now.
  eventHasCome(row, hash) {
    const key = this.itemKey(row.bundle, row.typeIndex);
    const asked = this.events.get(key) ?? [];
    const at = asked.findIndex((e) => e.of === hash);
    const heard = this.eventsHeard.get(key);
    return at >= 0 && asked[at].name === hash && heard?.counts[at] === asked[at].count && ((heard.fired >> at) & 1) === 1;
  }

  // A performance's next generation: the client starts what is new.
  performance(self, name, over) {
    const key = this.itemKey(self.row.bundle, self.row.typeIndex);
    const last = this.performances.get(key);
    const performance = { generation: (last?.performance?.generation ?? 0) + 1, name, override: over };
    const state = { performance, cues: name === NO_NAME ? [] : (last?.cues ?? []) };
    this.performances.set(key, state);
    self.writer.set(
      self.row,
      { kind: "machine", state },
      name === NO_NAME ? "stop_performance()" : `performance 0x${name.toString(16)}${over === undefined ? "" : ` over 0x${over.toString(16)}`}`
    );
    return true;
  }

  // A cue goes out with the name of the performance it is for, whether that one runs yet or not.
  cue(self, name, of) {
    const key = this.itemKey(self.row.bundle, self.row.typeIndex);
    const last = this.performances.get(key) ?? { cues: [] };
    const cues = [...last.cues, { performance: of ?? last.performance?.name ?? NO_NAME, name }].slice(-CUES);
    const state = { ...last, cues };
    this.performances.set(key, state);
    self.writer.set(self.row, { kind: "machine", state }, `cue 0x${name.toString(16)}`);
    return true;
  }

  answer(self, method) {
    const key = this.itemKey(self.row.bundle, self.row.typeIndex);
    switch (self.row.typeId) {
      case this.types.Squad:
        if (method === "count_at_firing_area") return this.atArea.get(key);
        if (method === "is_engaged") return this.engaged.get(key) === true;
        if (method === "is_fighting") return this.states.get(key) === SQUAD_FIGHTS;
        if (method === "alive_count") {
          const members = this.membersOf(self.row);
          return members.length > 0 && members.every((member) => this.members.get(member) === false) ? 0 : undefined;
        }
        return undefined;
      case this.types.Actor:
        return method === "is_alive" && this.members.get(key) === false ? false : undefined;
      case this.types.HopOn:
        return method === "is_active" ? this.hopOns.get(key) === true : undefined;
      case this.types.Object:
        return method === "is_held" ? this.held.get(key) !== undefined : undefined;
      case this.types.PlayerMonitor:
        return method === "test_all_inside" ? this.all.get(key) === true : undefined;
      default:
        return undefined;
    }
  }
}

// True when this added the temperament; undefined leaves it to BullShcript.
function moreTemperaments(bs, self, name) {
  const active = self.squad?.temperaments;
  if (typeof name !== "string" || !active) return undefined;
  if (active.size < TEMPERAMENTS_BULLSHCRIPT || active.size >= TEMPERAMENTS_56578) return undefined;
  active.add(nameHash(bs, name));
  self.writer.temperaments(self.row, [...active], `activate_temperament(${name})`);
  return true;
}

const NO_NAME = 0x811c9dc5;
const CUES = 4;
const EVENTS = 4;
// The state byte of a squad's record while it fights (script_bridge.rs SquadSense). In the one private capture read for it
// the live host gave a squad its next task in the tick in which that byte became 3, for every squad that had a next one.
const SQUAD_FIGHTS = 3;
const nameHash = (bs, name) => (/^0x[0-9a-f]+$/i.test(name) ? Number.parseInt(name, 16) : bs.api.fnv1(name)) >>> 0;

// <squad_member>.set_control_flag(bit, on): the two of a member's flags that BullShcript's set_blind (1) and set_deaf (2) leave
// out. deactivate_temperament() of a name that is not on the list sends the member's behaviour as it stands.
const CONTROL_FLAGS = new Set([8, 16]);
function controlFlag(bs, self, bit, on) {
  if (!CONTROL_FLAGS.has(bit) || !self.squad) {
    self.writer.note(`${self.path}:set_control_flag(${bit}) (8 or 16)`);
    return true;
  }
  self.squad.awarenessMask |= bit;
  self.squad.awarenessFlags = on ? self.squad.awarenessFlags | bit : self.squad.awarenessFlags & ~bit;
  return bs.nativeRegistry.lookup("deactivate_temperament")(self, ["0x0"]);
}

// <squad_member>.set_channel_scalar("0x…", value): a channel whose name is only known as a number.
const CHANNELS = 4;
function channel(bs, self, name, value) {
  const { channelScalars } = self.squad;
  const hash = nameHash(bs, name);
  if (!channelScalars.has(hash) && channelScalars.size >= CHANNELS) {
    self.writer.note(`${self.path}:set_channel_scalar(${name}) (${CHANNELS} are all a member has)`);
    return true;
  }
  channelScalars.set(hash, value);
  return bs.nativeRegistry.lookup("deactivate_temperament")(self, ["0x0"]);
}

// A channel named by its number is read as one in every activity: BullShcript's own verb would hash the text.
const numberedChannels = new WeakSet();
export function installChannelVerbs(bs) {
  if (numberedChannels.has(bs.nativeRegistry)) return;
  numberedChannels.add(bs.nativeRegistry);
  bs.nativeRegistry.rowVerb(
    (self) => self.row !== undefined && self.row.typeId === self.types.Actor && self.squad !== undefined,
    (self, method, args) => (method === "set_channel_scalar" && /^0x[0-9a-f]+$/i.test(String(args[0])) ? channel(bs, self, args[0], Number(args[1])) : undefined)
  );
}

// <squad_member>.listen_for_event(name) and stop_listening(name): the row's next number for that event; a name of its own takes
// the first of the four places that is free.
function listen(bs, reports, self, name, on) {
  const key = reports.itemKey(self.row.bundle, self.row.typeIndex);
  const asked = reports.events.get(key) ?? [];
  const hash = nameHash(bs, String(name));
  const at = asked.findIndex((e) => e.of === hash);
  const place = at >= 0 ? at : asked.length;
  if (place >= EVENTS || !self.squad) {
    self.writer.note(`${self.path}:listen_for_event(${name}) (${EVENTS} are all a member has)`);
    return true;
  }
  if (at < 0 && !on) return true;
  asked[place] = { of: hash, name: on ? hash : NO_NAME, count: (asked[place]?.count ?? 0) + 1 };
  reports.events.set(key, asked);
  return bs.nativeRegistry.lookup("deactivate_temperament")(self, ["0x0"]);
}

// An objective's reset() is for every one of its tasks: the live host changed all their bytes (0x808004FA: one byte a task,
// up to 24, and the count of resets at +0x18). BullShcript changes the first task's.
const OBJECTIVE_TASKS = 24;
function resetObjective(self) {
  const next = self.objective.slotValue === 1 ? 2 : 1;
  const tasks = Math.min(Math.max(self.row.tasks?.length ?? 0, 1), OBJECTIVE_TASKS);
  self.objective.slotValue = next;
  self.objective.generation = (self.objective.generation ?? 0) + 1;
  self.writer.set(
    self.row,
    { kind: "objective", state: { slots: new Array(tasks).fill(next), unk1: self.objective.generation } },
    `reset(): ${tasks} task(s) at ${next}`
  );
  return true;
}

// <objective_timer>.add_time(seconds) and cut_to(seconds). What stands goes on standing.
function moreTime(bs, self, method, seconds) {
  const { timer } = self.sequence ?? {};
  if (!timer?.started || !(seconds >= 0)) return true;
  if (method === "add_time") {
    timer.duration += seconds;
    timer.remaining += seconds;
  } else timer.remaining = Math.min(timer.remaining, seconds);
  const verb = timer.running ? "start" : "stop";
  return bs.nativeRegistry.lookup(verb)(self, [], verb);
}

// <squad>.reinforce(count): that many more bodies, whatever stands. BullShcript's respawn() only makes up for the dead, so the
// bodies go out here, with what its alive_count() measures a placement against (squad_natives.ts notePlacement).
function reinforce(bs, reports, self, count) {
  if (!(count > 0)) return true;
  const alive = bs.nativeRegistry.lookup("alive_count")(self, [], "alive_count");
  const { reports: said, state } = self.context;
  const key = reports.itemKey(self.row.bundle, self.row.typeIndex);
  reports.onPlacing?.(self.row, "respawn");
  self.writer.bodies(self.row, (state.bodiesFor(self.row.bundle, self.row.typeIndex) ?? 0) + count);
  Object.assign(self.squad, {
    deathsAtPlace: said.squadDeaths?.(key) ?? 0,
    desiredBodies: alive + count,
    incidentDeathsAtPlace: said.squadIncidentDeaths?.(key) ?? 0,
    respawnPending: true,
    tallyAtPlace: (said.squadTally?.(key) ?? []).reduce((sum, n) => sum + n, 0),
  });
  return true;
}

// <squad>.drop_squad(squad), drop_squad(squad, n): the squad's members put another one down (carriers.mjs), all it has or n of
// them. Its bodies go out with the drop, on top of those it was given before: the live host's count ran on.
function putDown(bs, reports, self, value, count) {
  const squad = bs.boundObjectOf(value)?.row;
  if (squad?.typeId !== self.types.Squad || squad.bundle !== self.row.bundle) {
    self.writer.note(`${self.path}:drop_squad() (not a squad of its bundle)`);
    return true;
  }
  const { state } = self.context;
  const row = { bundle: squad.bundle, typeId: squad.typeId, typeIndex: squad.typeIndex };
  const id = reports.onPutDown(self.row, row);
  self.writer.bodies(squad, (state.bodiesFor(row.bundle, row.typeIndex) ?? 0) + (count > 0 ? count : self.rows.roster(squad)), { carried: true });
  const own = { bundle: self.row.bundle, typeId: self.row.typeId, typeIndex: self.row.typeIndex };
  self.writer.set(self.row, { kind: "squad", state: { ...state.squad(own) } }, `drop_squad() #${id}`);
  return true;
}

// kill() of a squad: its members die, and what it is asked for after that counts from nothing. The live host sent the new
// generation with no bodies; BullShcript leaves those it was asked for before, and the next respawn() came on top of them.
function killed(bs, self) {
  const done = bs.nativeRegistry.lookup("kill")(self, []);
  self.writer.bodies(self.row, 0);
  return done;
}

// kill() of a squad group goes to its squads by the same way: BullShcript's own walks its children past every row verb.
function killedAll(bs, self) {
  if (self.children?.length > 0) {
    for (const child of self.children) killedAll(bs, child);
    return true;
  }
  return self.row?.typeId === self.types.Squad ? killed(bs, self) : bs.nativeRegistry.lookup("kill")(self, []);
}

// What a verb of a row says beyond BullShcript's own; undefined leaves it to BullShcript.
function moreOf(bs, self, method, args) {
  const reports = byWriter.get(self.writer);
  switch (self.row.typeId) {
    case self.types.Squad:
      if (method === "activate_temperament") return moreTemperaments(bs, self, args[0]);
      if (method === "place" || method === "respawn") reports.onPlacing?.(self.row, method);
      if (method === "drop_squad" && reports.onPutDown) return putDown(bs, reports, self, args[0], Number(args[1] ?? 0));
      if (method === "reinforce") return reinforce(bs, reports, self, Number(args[0]));
      if (method === "kill") return killed(bs, self);
      break;
    case self.types.Actor:
      if (method === "set_control_flag") return controlFlag(bs, self, Number(args[0]), Boolean(args[1]));
      if (method === "set_channel_scalar" && self.squad && /^0x[0-9a-f]+$/i.test(String(args[0]))) return channel(bs, self, args[0], Number(args[1]));
      if (method === "listen_for_event" || method === "stop_listening") return listen(bs, reports, self, args[0], method === "listen_for_event");
      if (method === "event_has_come") return reports.eventHasCome(self.row, nameHash(bs, String(args[0])));
      if (method === "get_shield_fraction") return reports.shields.get(reports.itemKey(self.row.bundle, self.row.typeIndex)) ?? 1;
      break;
    case self.types.Object:
      if (method === "set_device_position") reports.snapped.delete(reports.itemKey(self.row.bundle, self.row.typeIndex));
      if (method === "activate") reports.clocks.set(reports.itemKey(self.row.bundle, self.row.typeIndex), self);
      if (method === "add_time" || method === "cut_to") return moreTime(bs, self, method, Number(args[0]));
      break;
    case self.types.Objective:
      if (method === "reset") return resetObjective(self);
      break;
    case self.types.Machine:
      if (method === "stop_performance") return reports.performance(self, NO_NAME, NO_NAME);
      if (method === "start_performance" && typeof args[0] === "string") {
        return reports.performance(self, nameHash(bs, args[0]), typeof args[1] === "string" ? nameHash(bs, args[1]) : undefined);
      }
      if (method === "cue_performance" && typeof args[0] === "string") {
        return reports.cue(self, nameHash(bs, args[0]), typeof args[1] === "string" ? nameHash(bs, args[1]) : undefined);
      }
      break;
    default:
  }
  return reports.answer(self, method);
}

const zoneVerbs = new WeakSet();

const leaveVerbs = new WeakSet();

// Where kill() reaches the client (named_members.mjs comeAndGo) it empties the squad, or every squad of a group, or the next
// place() would change nothing. Once per verb table.
export function installLeaveVerbs(bs) {
  if (leaveVerbs.has(bs.nativeRegistry)) return;
  leaveVerbs.add(bs.nativeRegistry);
  bs.nativeRegistry.rowVerb(
    (self) => comeAndGo() && (self.children?.length > 0 || self.row?.typeId === self.types.Squad),
    (self, method) => (method === "kill" ? killedAll(bs, self) : undefined)
  );
}

// In every activity, not only those of D1_AH_SCRIPTS_ROWS_ACTIVITIES: activate() and deactivate() of a trigger group bound
// to a volume name it. A group bound to none stays BullShcript's. Once per verb table, ahead of installRowReportVerbs.
export function installZoneVerbs(bs) {
  if (zoneVerbs.has(bs.nativeRegistry)) return;
  zoneVerbs.add(bs.nativeRegistry);
  bs.nativeRegistry.rowVerb(
    (self) => self.row !== undefined && self.row.typeId === self.types.TriggerGroup && self.watched !== undefined,
    (self, method) => {
      if (method !== "activate" && method !== "deactivate") return undefined;
      const { bundle, typeId, typeIndex } = self.watched;
      const state = { state: method === "activate" ? 1 : 0, volume: { bundle, typeId, typeIndex } };
      self.writer.set(self.row, { kind: "triggerGroup", state }, `trigger group ${method}()`);
      return true;
    }
  );
  if (bs.nativeRegistry.verb) installEffectVerbs(bs);
}

// One more predicate of a filter row's: the client applies them one after the other.
export function addPredicate(self, predicate, what) {
  if (self.row?.typeId !== self.types.ObjectFilter) return true;
  self.objectRow.filterPredicates.push(predicate);
  self.writer.set(
    self.row,
    { kind: "objectFilter", state: { predicates: [...self.objectRow.filterPredicates] } },
    `${what} (${self.objectRow.filterPredicates.length} predicate(s))`
  );
  return true;
}

// The volume a script hands over, as a row the host can name.
function volumeOf(bs, self, value) {
  const row = bs.boundObjectOf(value)?.row;
  return row?.typeId === self.types.TriggerVolume ? { bundle: row.bundle, typeId: row.typeId, typeIndex: row.typeIndex } : undefined;
}

// Filter predicates the host has no 56578 encoding for (row_encoders.rs predicates_image): such a filter row is never sent.
const NO_ENCODING = new Set(["combatantType", "playersOnTeam"]);

// In every activity as well: what an effect is put on, and the filter that says who has it. The host sends neither without its
// setting (D1_AH_SCRIPTS_HOP_ONS).
function installEffectVerbs(bs) {
  // <object>.snap_device_position(position): the position goes out with the object; only with row settings on also as a
  // command that puts it there at once (outgoing()).
  bs.nativeRegistry.verb("snap_device_position", (self, args) => {
    const own = byWriter.get(self.writer);
    if (self.row?.typeId === self.types.Object) own?.snapped.add(own.itemKey(self.row.bundle, self.row.typeIndex));
    return bs.nativeRegistry.lookup("set_device_position")(self, args, "set_device_position");
  });
  // A hop-on that names such a filter is not sent either: it would go on with no filter.
  bs.nativeRegistry.rowVerb(
    (self) => self.row !== undefined && self.row.typeId === self.types.HopOn,
    (self, method, args) => {
      if (method !== "set_filter" && method !== "set_filter_once") return undefined;
      const predicates = bs.boundObjectOf(args[0])?.objectRow?.filterPredicates;
      if (!predicates?.some((p) => NO_ENCODING.has(p.kind))) return undefined;
      self.writer.note(`${self.path}:${method}() not sent: the filter has a predicate with no encoding`);
      return true;
    }
  );
  bs.nativeRegistry.verb("set_all_players", (self) => {
    if (self.row?.typeId === self.types.HopOn) {
      self.writer.set(self.row, { kind: "hopOn", state: { once: true, players: true } }, "hop-on set_all_players()");
    }
    return true;
  });
  bs.nativeRegistry.verb("keep_all_players", (self) => {
    if (self.row?.typeId === self.types.HopOn) {
      self.writer.set(self.row, { kind: "hopOn", state: { once: false, players: true } }, "hop-on keep_all_players()");
    }
    return true;
  });
  bs.nativeRegistry.verb("set_filter_once", (self, args) => {
    const filter = bs.boundObjectOf(args[0])?.row;
    if (self.row?.typeId !== self.types.HopOn || filter?.typeId !== self.types.ObjectFilter) {
      self.writer.note(`${self.path}:set_filter_once() (not a hop-on and an object filter)`);
      return true;
    }
    const item = { bundle: filter.bundle, typeId: filter.typeId, typeIndex: filter.typeIndex };
    self.writer.set(self.row, { kind: "hopOn", state: { filter: item, once: true } }, `hop-on set_filter_once(${filter.name})`);
    return true;
  });
  bs.nativeRegistry.verb("set_volume", (self, args) => {
    const volume = volumeOf(bs, self, args[0]);
    if (self.row?.typeId !== self.types.HopOn || !volume) {
      self.writer.note(`${self.path}:set_volume() (not a hop-on and a volume)`);
      return true;
    }
    self.writer.set(self.row, { kind: "hopOn", state: { volume } }, "hop-on set_volume()");
    return true;
  });
  bs.nativeRegistry.verb("add_all_players", (self) => addPredicate(self, { kind: "allPlayers" }, "add_all_players()"));
  const status = (remove) => (self, args) =>
    addPredicate(self, { kind: "status", remove, statusNameHash: nameHash(bs, String(args[0])) }, `status ${args[0]}${remove ? " left out" : ""}`);
  bs.nativeRegistry.verb("add_status", status(false));
  bs.nativeRegistry.verb("leave_out_status", status(true));
  const where = (verb, inside) => (self, args) => {
    const volume = volumeOf(bs, self, args[0]);
    if (volume) return addPredicate(self, { inside, item: volume, kind: "volume", remove: true }, `${verb}()`);
    self.writer.note(`${self.path}:${verb}() (not a volume)`);
    return true;
  };
  bs.nativeRegistry.verb("leave_out", where("leave_out", true));
  bs.nativeRegistry.verb("keep_in", where("keep_in", false));
}

// Once per verb table (it is shared by every runtime of a BullShcript checkout). An undefined answer goes on to
// BullShcript's own verb.
export function installRowReportVerbs(bs) {
  if (installed.has(bs.nativeRegistry)) return;
  installed.add(bs.nativeRegistry);
  bs.nativeRegistry.rowVerb(
    (self) => self.row !== undefined && byWriter.has(self.writer),
    (self, method, args) => moreOf(bs, self, method, args)
  );
  if (!bs.nativeRegistry.verb) return;
  // set_respawn_point(slice_set, name): the named spawn points of that slice set the party comes back at, until another
  // is set or clear_respawn_point().
  const respawnAt = (self, point) => {
    const own = byWriter.get(self.writer);
    if (!own || self.row?.typeId !== self.types.Lifetime) return true;
    own.respawnPoint = point;
    self.writer.set(self.row, { kind: "lifetime", state: own.lifetime?.state ?? {} }, `respawn point ${point ? point.name.toString(16) : "none"}`);
    return true;
  };
  // set_quarantine(slice_set, volume, name): where the party has to be from now on. The client puts a player who stays
  // outside of that volume, or of its part of the map, at the named spawn points of that slice set.
  const quarantineAt = (self, place) => {
    const own = byWriter.get(self.writer);
    if (!own || self.row?.typeId !== self.types.Lifetime) return true;
    own.quarantine = place;
    self.writer.set(self.row, { kind: "lifetime", state: own.lifetime?.state ?? {} }, `quarantine ${place ? place.name.toString(16) : "none"}`);
    return true;
  };
  bs.nativeRegistry.verb("set_quarantine", (self, args) => {
    const volume = volumeOf(bs, self, args[1]);
    if (volume) return quarantineAt(self, { sliceSet: Number(args[0]), volume, name: nameHash(bs, args[2]) });
    self.writer.note(`${self.path}:set_quarantine() (not a volume)`);
    return true;
  });
  bs.nativeRegistry.verb("clear_quarantine", (self) => quarantineAt(self, null));
  bs.nativeRegistry.verb("set_respawn_point", (self, args) => respawnAt(self, { sliceSet: Number(args[0]), name: nameHash(bs, args[1]) }));
  bs.nativeRegistry.verb("clear_respawn_point", (self) => respawnAt(self, null));
  bs.nativeRegistry.verb("import_only_bind_row", (self, args) => {
    const own = byWriter.get(self.writer);
    const row = own?.rowNamed(Number(args[0]), String(args[1]));
    self.writer.note(`${self.path}:import_only_bind_row(${args.join(", ")}) ${row ? `-> ${row.typeId}/${row.typeIndex}` : "(no such row)"}`);
    if (!row) return true;
    self.row = row;
    own.boundHere.add(self.path);
    return true;
  });
  bs.nativeRegistry.verb("make_carryable", (self) => {
    if (self.row?.typeId === self.types.Object) byWriter.get(self.writer)?.carryable.add(byWriter.get(self.writer).itemKey(self.row.bundle, self.row.typeIndex));
    return true;
  });
  bs.nativeRegistry.verb("set_device_power", (self, args) => {
    if (self.row?.typeId === self.types.Object) byWriter.get(self.writer)?.setPower(self, Number(args[0]) || 0);
    return true;
  });
  // The marker goes out with the object's next change, or by itself on one that is there.
  const mark = (shown) => (self, args) => {
    const own = byWriter.get(self.writer);
    if (!own || self.row?.typeId !== self.types.Object) return true;
    const key = own.itemKey(self.row.bundle, self.row.typeIndex);
    own.markers.set(key, { shown, which: Number(args[0] ?? -1) });
    const state = own.objects.get(key)?.state;
    if (state?.present) self.writer.set(self.row, { kind: "object", state }, `${shown ? "show" : "hide"}_marker(${args[0]})`);
    return true;
  };
  bs.nativeRegistry.verb("count_inside", (self) =>
    self.row?.typeId === self.types.SafeZone ? (self.context.reports.safeZoneInside(byWriter.get(self.writer)?.itemKey(self.row.bundle, self.row.typeIndex)) ?? 0) : 0
  );
  bs.nativeRegistry.verb("show_marker", mark(true));
  bs.nativeRegistry.verb("hide_marker", mark(false));
}
