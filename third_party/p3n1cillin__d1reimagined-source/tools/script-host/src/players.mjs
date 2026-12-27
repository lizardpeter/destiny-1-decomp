// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Which player it was, and what a script can do to one of them. BullShcript's scripts know the players only together: a
// flag is on all of them, an object was used, a report came in. A raid asks who (who carries the relic, who took the
// brand), and marks him. The host names him by his key (PROTOCOL.md: `key` of incident, trigger, interaction and object_held); to
// a script a player is that string, "" is nobody and "?" somebody the client did not name.
//
//   <incident_listener>.listen_for(name)     from now on, the client's reports of that name (a name or a "0x…" hash)
//   <incident_listener>.next_player()        whom the next of them is about; "" once all are read
//   <incident_listener>.announce(name)       the host says the incident itself: one of the game's lines in everybody's feed
//   <incident_listener>.announce(name, player)    the same for a line about somebody ("picked up a Relic")
//   <player_trigger>.tripped_by()            who tripped it since it was last set (reset())
//   <player_monitor>.is_down(player)         he has died and is not back yet, wherever he is
//   <player_monitor>.standing_player(n)      one of the party who is on his feet, the n-th, counted round; "" when nobody is
//   <object>.holder()                        who carries it
//   <object>.next_user()                     who used it (its interactable): each use once, in their order
//   <activity_flag>.add_player(player)       the flag is on him as well, whatever it is on the others
//   <object_filter>.add_player(player)       the filter names him (his player bundle's row, 0x808005F2)
//   <activity_flag>.remove_player(player)    <activity_flag>.remove_players()    <activity_flag>.has_player(player)
//
// An object with no import identifier is reported used by no name (incident 3569 carries the empty one): it is then the one the
// scripts have enabled for that player, first the one a flag of his own or a filter with his name opens. With none of those it is
// one the scripts never said anything of, so that anybody can use it (a chest), and whose next_user() they ask for.

import { addPredicate } from "./row_reports.mjs";

const SOMEBODY = "?";
const installed = new WeakSet();
const byWriter = new WeakMap();
const hashOf = (bs, name) => (/^0x[0-9a-f]+$/i.test(name) ? Number.parseInt(name, 16) : bs.api.fnv1(String(name))) >>> 0;

export class Players {
  // out(message): to the activity host. keys(): the players there are, by key.
  constructor({ runtime, types, itemKey, out, keys }) {
    this.types = types;
    this.itemKey = itemKey;
    this.out = out;
    this.keys = keys;
    this.objects = new Map();
    this.filters = new Map();
    this.flags = new Map();
    this.shared = new Set();
    this.reports = new Map();
    this.uses = new Map();
    this.held = new Map();
    this.tripped = new Map();
    this.fallen = new Set();
    this.cursors = new WeakMap();
    this.asked = new Set();
    byWriter.set(runtime.writer, this);
  }

  // The world begins again: nobody has done anything, and nobody carries a flag of his own.
  wiped() {
    for (const [hash, players] of this.flags) for (const player of players) this.out({ active: false, hash, player, type: "activity_flag" });
    for (const map of [this.flags, this.reports, this.uses, this.held, this.tripped, this.fallen]) map.clear();
    this.cursors = new WeakMap();
  }

  // The row went back to what the content gives it.
  forget(row) {
    const key = this.itemKey(row.bundle, row.typeIndex);
    for (const map of [this.objects, this.filters, this.uses, this.held, this.tripped, this.asked]) map.delete(key);
  }

  // A change as it goes out: which objects can be used, and what the filters let through.
  changed(change) {
    const key = this.itemKey(change.item.bundle, change.item.typeIndex);
    if (change.kind === "object") {
      const [last, state] = [this.objects.get(key)?.state, change.state ?? {}];
      // Taken away or made anew: nobody has that one in his hands.
      if (!state.present || state.incarnation !== last?.incarnation) this.held.delete(key);
      this.objects.set(key, { item: change.item, state });
    } else if (change.kind === "objectFilter") this.filters.set(key, change.state?.predicates ?? []);
    else if (change.kind === "playerTrigger") this.tripped.delete(key);
  }

  died(key) {
    this.fallen.add(String(key));
  }

  // He stands again; without a name, everybody does.
  lives(key) {
    if (key === undefined) this.fallen.clear();
    else this.fallen.delete(String(key));
  }

  // The flags on everybody, as the scripts raise and clear them.
  everybody(hash, active) {
    if (active) this.shared.add(hash >>> 0);
    else this.shared.delete(hash >>> 0);
  }

  // A report's player; with one player in the game it can only be him.
  who(key) {
    if (key !== undefined) return String(key);
    const keys = this.keys();
    return keys.length === 1 ? String(keys[0]) : SOMEBODY;
  }

  incident(hash, key) {
    this.reports.get(hash)?.push(key === undefined ? SOMEBODY : String(key));
  }

  trips(row, key) {
    this.tripped.set(this.itemKey(row.bundle, row.typeIndex), this.who(key));
  }

  holds(msg, row) {
    this.held.set(this.itemKey(row.bundle, row.typeIndex), msg.held ? this.who(msg.key) : "");
  }

  // How far the scripts have opened an object to a player: 0 not at all, 1 to everybody, 2 by a flag that everybody has,
  // 3 by one that is his own.
  opened(object, player) {
    const { interactable, present } = object.state;
    if (!present || !interactable) return 0;
    if (!interactable.filter) return interactable.enabled ? 1 : 0;
    const filter = this.itemKey(interactable.filter.bundle, interactable.filter.typeIndex);
    let most = 0;
    for (const p of this.filters.get(filter) ?? []) {
      if (p.kind === "allPlayers") most = Math.max(most, 1);
      if (p.kind === "player" && p.item.player === player) most = 3;
      if (p.kind !== "playersWithActivityFlag") continue;
      if (this.flags.get(p.flagNameHash >>> 0)?.has(player)) most = 3;
      else if (this.shared.has(p.flagNameHash >>> 0)) most = Math.max(most, 2);
    }
    // `enabled` beside a filter: for everybody but those it names.
    return interactable.enabled ? (most > 0 ? 0 : 1) : most;
  }

  // The object an interaction without a name is about.
  usedBy(player) {
    let best;
    for (const [key, object] of this.objects) {
      const opened = this.opened(object, player);
      if (opened > 1 && opened > (best?.opened ?? 0)) best = { item: object.item, key, opened };
    }
    if (best) return best;
    for (const key of this.asked) {
      const { item, state } = this.objects.get(key) ?? {};
      if (state?.present && !state.interactable) best = { item, key, opened: 0 };
    }
    return best;
  }

  used(key, player) {
    if (!this.uses.has(key)) this.uses.set(key, []);
    this.uses.get(key).push(player);
  }
}

const own = (self) => byWriter.get(self.writer);

// Once per verb table, like the rows' verbs (row_reports.mjs).
export function installPlayerVerbs(bs) {
  if (installed.has(bs.nativeRegistry) || !bs.nativeRegistry.verb) return;
  installed.add(bs.nativeRegistry);
  const verb = (name, run) => bs.nativeRegistry.verb(name, (self, args) => (own(self) ? run(own(self), self, args) : true));
  const flagOf = (self) => (self.handle === undefined ? undefined : hashOf(bs, self.handle));
  const objectKey = (players, self) => (self.row?.typeId === self.types.Object ? players.itemKey(self.row.bundle, self.row.typeIndex) : undefined);

  verb("listen_for", (players, self, args) => {
    const hash = hashOf(bs, args[0]);
    if (!players.reports.has(hash)) players.reports.set(hash, []);
    players.cursors.set(self, { at: players.reports.get(hash).length, hash });
    self.writer.note(`${self.path}:listen_for(${args[0]})`);
    return true;
  });
  verb("next_player", (players, self) => {
    const cursor = players.cursors.get(self);
    const player = cursor && players.reports.get(cursor.hash)?.[cursor.at];
    if (player === undefined) return "";
    cursor.at += 1;
    self.writer.note(`${self.path}:next_player() -> ${player}`);
    return player;
  });
  verb("announce", (players, self, args) => {
    const hash = hashOf(bs, args[0]);
    const player = args[1] === undefined || args[1] === null ? undefined : String(args[1]);
    if (player === "" || player === SOMEBODY) return true;
    players.out({ name_hash: hash, ...(player === undefined ? {} : { player }), type: "announce" });
    self.writer.note(`${self.path}:announce(${args.join(", ")})`);
    return true;
  });
  verb("tripped_by", (players, self) => (self.row?.typeId === self.types.PlayerTrigger ? players.tripped.get(players.itemKey(self.row.bundle, self.row.typeIndex)) : undefined) ?? "");
  verb("is_down", (players, self, args) => players.fallen.has(String(args[0] ?? "")));
  // no player of the party is down (ours: the generated idle release counts only then)
  verb("everyone_standing", (players) => players.keys().every((key) => !players.fallen.has(key)));
  verb("standing_player", (players, self, args) => {
    const standing = players.keys().filter((key) => !players.fallen.has(key));
    const player = standing[Math.abs(Math.trunc(Number(args[0] ?? 0))) % (standing.length || 1)] ?? "";
    self.writer.note(`${self.path}:standing_player(${args[0]}) -> ${player}`);
    return player;
  });
  verb("holder", (players, self) => players.held.get(objectKey(players, self)) ?? "");
  verb("next_user", (players, self) => {
    const key = objectKey(players, self);
    players.asked.add(key);
    return players.uses.get(key)?.shift() ?? "";
  });
  const change = (active) => (players, self, args) => {
    const [hash, player] = [flagOf(self), String(args[0] ?? "")];
    if (hash === undefined || player === "" || player === SOMEBODY) return true;
    if (!players.flags.has(hash)) players.flags.set(hash, new Set());
    const holders = players.flags.get(hash);
    if (holders.has(player) === active) return true;
    if (active) holders.add(player);
    else holders.delete(player);
    players.out({ active, hash, player, type: "activity_flag" });
    self.writer.note(`${self.path} activity flag ${self.handle} ${active ? "set on" : "taken from"} ${player}`);
    return true;
  };
  const flagged = change(true);
  verb("add_player", (players, self, args) => {
    if (self.row?.typeId !== self.types.ObjectFilter) return flagged(players, self, args);
    const player = String(args[0] ?? "");
    return player === "" || player === SOMEBODY ? true : addPredicate(self, { item: { player }, kind: "player" }, `add_player(${player})`);
  });
  verb("remove_player", change(false));
  verb("remove_players", (players, self) => {
    for (const player of [...(players.flags.get(flagOf(self)) ?? [])]) change(false)(players, self, [player]);
    return true;
  });
  verb("has_player", (players, self, args) => players.flags.get(flagOf(self))?.has(String(args[0])) === true);
}
