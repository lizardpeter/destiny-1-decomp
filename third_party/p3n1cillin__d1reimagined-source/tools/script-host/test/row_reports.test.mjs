// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

import assert from "node:assert/strict";
import { it } from "node:test";
import { RowReports, installRowReportVerbs, installZoneVerbs, overCells, splitSquad } from "../src/row_reports.mjs";

const types = { Squad: 1, Actor: 2, Objective: 3, Object: 4, Lifetime: 16, HopOn: 24, PlayerMonitor: 28, TriggerGroup: 30, Machine: 40 };
const itemKey = (bundle, typeIndex) => `${bundle}:${typeIndex}`;
const rowOf = (typeId, typeIndex = 5) => ({ bundle: 9, typeId, typeIndex });

function setup() {
  const records = new Map();
  const runtime = { writer: {}, world: { at: (key) => records.get(key) } };
  const reports = new RowReports(runtime, types, itemKey);
  const verbs = [];
  const commands = {};
  const bs = {
    api: { fnv1: () => 7 },
    boundObjectOf: (value) => value,
    nativeRegistry: { rowVerb: (applies, handler) => verbs.push({ applies, handler }), verb: (name, handler) => { commands[name] = handler; } },
  };
  installRowReportVerbs(bs);
  installRowReportVerbs(bs);
  assert.equal(verbs.length, 1, "installed once per verb table");
  const call = (row, method, writer = runtime.writer, args = [], more = {}) => {
    const self = { row, writer, types, ...more };
    return verbs[0].applies(self) ? verbs[0].handler(self, method, args) : undefined;
  };
  const squad = (state) => reports.changed({ kind: "squad", item: rowOf(1), state });
  return { call, commands, records, reports, squad };
}

it("leaves every verb to BullShcript until the host reports something", () => {
  const { call } = setup();
  assert.equal(call(rowOf(1), "count_at_firing_area"), undefined);
  assert.equal(call(rowOf(1), "alive_count"), undefined);
  assert.equal(call(rowOf(1), "is_engaged"), false);
  assert.equal(call(rowOf(24), "is_active"), false);
  assert.equal(call(rowOf(4), "is_held"), false);
  assert.equal(call(rowOf(4), "is_alive"), undefined);
  assert.equal(call(rowOf(1), "count_at_firing_area", {}), undefined, "another runtime's row");
});

it("takes a named member that stood and has no unit any more for dead, and its squad with it", () => {
  const { call, reports } = setup();
  reports.named = { squads: new Map([["9:5", { cells: 1, members: [6] }], ["9:7", { cells: 2, members: [8] }]]) };
  const member = rowOf(2, 6);
  const alive = () => [call(member, "is_alive"), call(rowOf(1), "alive_count")];
  reports.member(member, false);
  assert.deepEqual(alive(), [undefined, undefined], "not made yet is not dead");
  reports.member(member, true);
  assert.deepEqual(alive(), [undefined, undefined], "BullShcript's own count while it stands");
  reports.member(member, false);
  assert.deepEqual(alive(), [false, 0]);
  const place = (wave) => reports.changed({ kind: "squad", item: rowOf(1), state: { wave, bodies: 1, placedAt: 1 } });
  place(0);
  place(1);
  assert.deepEqual(alive(), [undefined, undefined], "placed again");
  const actor = (incarnation) => reports.changed({ kind: "actor", item: member, state: { placed: true, incarnation } });
  actor(1);
  reports.member(member, true);
  reports.member(member, false);
  actor(1);
  assert.equal(call(member, "is_alive"), false, "new orders are not a new unit");
  actor(2);
  assert.equal(call(member, "is_alive"), undefined);
  reports.member(rowOf(2, 8), true);
  reports.member(rowOf(2, 8), false);
  assert.equal(call(rowOf(1, 7), "alive_count"), undefined, "a squad with other bodies keeps its counts");
});

it("knows whether everybody stands in a volume", () => {
  const { call, reports } = setup();
  assert.equal(call(rowOf(28), "test_all_inside"), false);
  assert.equal(reports.take({ type: "monitor_all", all: true }, rowOf(28)), true);
  assert.equal(call(rowOf(28), "test_all_inside"), true);
  assert.equal(call(rowOf(28), "test_any_inside"), undefined);
});

it("answers from the last report, and starts over with a new placement but not with a refill", () => {
  const { call, records, reports, squad } = setup();
  squad({ wave: 0, bodies: 3, placedAt: 1 });
  reports.take({ type: "squad_at_area", count: 2 }, rowOf(1));
  reports.take({ type: "squad_engaged", engaged: true }, rowOf(1));
  records.set("9:5", { squadAlive: 1, tally: [2] });
  squad({ wave: 0, bodies: 5, placedAt: 9 });
  assert.deepEqual([call(rowOf(1), "count_at_firing_area"), call(rowOf(1), "is_engaged")], [2, true], "a refill keeps them");
  assert.deepEqual(records.get("9:5"), { squadAlive: 1, tally: [2] });
  squad({ wave: 0, bodies: 0, placedAt: 9 });
  assert.deepEqual([call(rowOf(1), "count_at_firing_area"), call(rowOf(1), "is_engaged")], [0, false], "removed");
  assert.deepEqual(records.get("9:5"), {}, "the last placement's counts are gone with it");
  records.set("9:5", { squadAlive: 0, tally: [5] });
  squad({ wave: 0, bodies: 3, placedAt: 20 });
  assert.deepEqual(records.get("9:5"), {}, "placed again");
  records.set("9:5", { squadAlive: 3, tally: [0] });
  squad({ wave: 0, bodies: 3, placedAt: 20, killed: 1 });
  assert.deepEqual(records.get("9:5"), {}, "killed");
});

it("knows whether a hop-on is on something and whether an object is carried", () => {
  const { call, records, reports } = setup();
  const object = (incarnation) => reports.changed({ kind: "object", item: rowOf(4), state: { incarnation, present: true } });
  assert.equal(reports.take({ type: "hop_on", active: true }, rowOf(24)), true);
  assert.equal(call(rowOf(24), "is_active"), true);
  object(1);
  reports.take({ type: "object_held", held: true, key: "k" }, rowOf(4));
  records.set("9:5", { objectAlive: false });
  object(1);
  assert.deepEqual([call(rowOf(4), "is_held"), records.get("9:5")], [true, { objectAlive: false }]);
  object(2);
  assert.deepEqual([call(rowOf(4), "is_held"), records.get("9:5")], [false, {}], "made again");
  reports.take({ type: "object_held", held: true }, rowOf(4));
  reports.take({ type: "object_held", held: false }, rowOf(4));
  assert.equal(call(rowOf(4), "is_held"), false);
  assert.equal(reports.take({ type: "squad_alive", count: 1 }, rowOf(1)), false);
  reports.clear();
  assert.equal(call(rowOf(24), "is_active"), false);
});

it("adds a squad's fifth and sixth temperament itself", () => {
  const verbs = [];
  const runtime = { writer: { temperaments: (row, hashes) => sent.push(hashes) }, world: { at: () => undefined } };
  const sent = [];
  new RowReports(runtime, types, itemKey);
  installRowReportVerbs({ api: { fnv1: () => 77 }, nativeRegistry: { rowVerb: (applies, handler) => verbs.push(handler), verb: () => {} } });
  const self = { row: rowOf(1), types, writer: runtime.writer, squad: { temperaments: new Set([1, 2, 3]) } };
  const add = (name) => verbs[0](self, "activate_temperament", [name]);
  assert.equal(add("0x4"), undefined, "BullShcript's own four");
  self.squad.temperaments.add(4);
  assert.equal(add("0xE41EE95C"), true);
  assert.equal(add("temper_a"), true);
  assert.equal(add("temper_b"), undefined, "six is the list");
  assert.deepEqual(sent, [[1, 2, 3, 4, 0xe41ee95c], [1, 2, 3, 4, 0xe41ee95c, 77]]);
});

it("aims a hop-on at every player and adds every player to a filter, without any row setting", () => {
  const commands = {};
  installZoneVerbs({ boundObjectOf: (v) => v, nativeRegistry: { rowVerb: () => {}, verb: (name, handler) => (commands[name] = handler) } });
  const sent = [];
  const self = (typeId) => ({ row: rowOf(typeId), types: { ...types, ObjectFilter: 33 }, path: "row", writer: { set: (row, change) => sent.push(change) }, objectRow: { filterPredicates: [] } });
  assert.equal(commands.set_all_players(self(24)), true);
  assert.equal(commands.add_all_players(self(33)), true);
  commands.set_all_players(self(4));
  commands.add_all_players(self(24));
  const hopOn = { ...self(24), path: "ho" };
  hopOn.writer.note = () => {};
  commands.set_filter_once(hopOn, [{ row: { ...rowOf(33, 8), name: "of" } }]);
  commands.set_filter_once(hopOn, [{ row: rowOf(4) }]);
  assert.deepEqual(sent, [
    { kind: "hopOn", state: { once: true, players: true } },
    { kind: "objectFilter", state: { predicates: [{ kind: "allPlayers" }] } },
    { kind: "hopOn", state: { once: true, filter: { bundle: 9, typeId: 33, typeIndex: 8 } } },
  ]);
});

it("sends a trigger group with the volume its script bound it to, without any row setting", () => {
  const sent = [];
  const writer = { set: (row, change) => sent.push(change) };
  const verbs = [];
  const bs = { nativeRegistry: { rowVerb: (applies, handler) => verbs.push({ applies, handler }) } };
  installZoneVerbs(bs);
  installZoneVerbs(bs);
  assert.equal(verbs.length, 1, "installed once per verb table");
  const call = (method, more = {}) => {
    const self = { row: rowOf(30), writer, types, ...more };
    return verbs[0].applies(self) ? verbs[0].handler(self, method) : undefined;
  };
  assert.equal(call("activate"), undefined, "none bound: BullShcript's own verb");
  const bound = { watched: { ...rowOf(58, 3), name: "tv" } };
  assert.equal(call("activate", bound), true);
  assert.equal(call("deactivate", bound), true);
  const volume = { bundle: 9, typeId: 58, typeIndex: 3 };
  assert.deepEqual(sent, [
    { kind: "triggerGroup", state: { state: 1, volume } },
    { kind: "triggerGroup", state: { state: 0, volume } },
  ]);
});

it("runs a performance by itself or over another, gives it a cue, and ends it", () => {
  const { call } = setup();
  const sent = [];
  const runtime = { writer: { set: (row, change) => sent.push(change.state) }, world: { at: () => undefined } };
  new RowReports(runtime, types, itemKey);
  call(rowOf(40), "start_performance", runtime.writer, ["cue"]);
  call(rowOf(40), "start_performance", runtime.writer, ["cue", "0x10"]);
  call(rowOf(40), "cue_performance", runtime.writer, ["0x20"]);
  call(rowOf(40), "cue_performance", runtime.writer, ["0x21", "0x11"]);
  call(rowOf(40), "stop_performance", runtime.writer);
  // One count for all of them: the client starts what is new. A cue is for the one that runs, or for the one it names, and none outlives the end.
  assert.deepEqual(sent.map((s) => s.performance), [
    { generation: 1, name: 7, override: undefined },
    { generation: 2, name: 7, override: 16 },
    { generation: 2, name: 7, override: 16 },
    { generation: 2, name: 7, override: 16 },
    { generation: 3, name: 0x811c9dc5, override: 0x811c9dc5 },
  ]);
  assert.deepEqual(sent.map((s) => s.cues), [[], [], [{ performance: 7, name: 0x20 }], [{ performance: 7, name: 0x20 }, { performance: 0x11, name: 0x21 }], []]);
});

it("sends the carry command with an object a script made carryable", () => {
  const { commands, reports } = setup();
  const writer = {};
  const runtime = { writer, world: { at: () => undefined } };
  const own = new RowReports(runtime, types, itemKey);
  const change = (typeIndex, state) => ({ kind: "object", item: rowOf(4, typeIndex), state });
  const plain = change(6, { incarnation: 1, present: true });
  assert.equal(own.outgoing(plain), plain);
  commands.make_carryable({ row: rowOf(4, 6), types, writer });
  assert.deepEqual(own.outgoing(plain).state, { incarnation: 1, present: true, commands: [{ carry: true }] });
  assert.equal(own.outgoing(change(6, { incarnation: 2, present: false })).state.commands, undefined, "gone");
  assert.equal(own.outgoing(change(7, { incarnation: 1, present: true })).state.commands, undefined);
  own.forget(rowOf(4, 6));
  assert.equal(own.outgoing(plain), plain, "after a hard wipe the script says it again");
  assert.equal(reports.outgoing(plain), plain, "another session's row");
});

it("puts a device at its position at once when a script says so, and moves it again after that", () => {
  const { call, commands } = setup();
  const moved = [];
  const registry = { verb: (name, handler) => { commands[name] = handler; }, rowVerb: () => {}, lookup: () => (self, args) => moved.push(args[0]) };
  const bs = { api: { fnv1: () => 7 }, boundObjectOf: (value) => value, nativeRegistry: registry };
  installZoneVerbs(bs);
  installRowReportVerbs(bs);
  const writer = {};
  const own = new RowReports({ writer, world: { at: () => undefined } }, types, itemKey);
  const change = (position, revision) => ({ kind: "object", item: rowOf(4, 6), state: { incarnation: 1, present: true, device: { position, revision } } });
  commands.snap_device_position({ row: rowOf(4, 6), types, writer }, [1]);
  assert.deepEqual(moved, [1], "the position itself is BullShcript's");
  assert.deepEqual(own.outgoing(change(1, 2)).state.commands, [{ device: { channels: [[0, 0, 1], [0, 0, 0], [2, 1, 1]] } }]);
  assert.equal(own.outgoing({ ...change(1, 2), item: rowOf(4, 7) }).state.commands, undefined, "no other object");
  assert.equal(call(rowOf(4, 6), "set_device_position", writer, [0]), undefined, "goes on to BullShcript");
  assert.equal(own.outgoing(change(0, 3)).state.commands, undefined);
});

it("sends a device's power as its first channel, one command with the position, until the object is made anew", () => {
  const { commands } = setup();
  const sent = [];
  const notes = [];
  const writer = { note: (line) => notes.push(line), send: (change) => sent.push(own.outgoing(change)) };
  const own = new RowReports({ writer, world: { at: () => undefined } }, types, itemKey);
  const self = { row: rowOf(4, 6), types, writer, path: "piece" };
  const change = (incarnation, device) => ({ kind: "object", item: rowOf(4, 6), state: { incarnation, present: true, device } });
  const channels = (out) => out.state.commands.map((c) => c.device.channels);
  commands.set_device_power(self, [0]);
  assert.deepEqual([sent.length, notes.length], [0, 1], "not made yet");
  own.outgoing(change(1));
  commands.set_device_power(self, [0]);
  assert.deepEqual(channels(sent.at(-1)), [[[1, 0, 0], [0, 0, 0], [0, 0, 0]]], "hidden");
  commands.set_device_power(self, [1]);
  assert.deepEqual(channels(sent.at(-1)), [[[2, 0, 1], [0, 0, 0], [0, 0, 0]]], "there, the counter one up");
  assert.deepEqual(channels(own.outgoing(change(1, { position: 1, revision: 3 }))), [[[2, 0, 1], [0, 0, 0], [3, 0, 1]]], "kept with a later position");
  assert.equal(own.outgoing(change(2)).state.commands, undefined, "a new object");
  own.forget(rowOf(4, 6));
  own.outgoing(change(3));
  commands.set_device_power(self, [0]);
  assert.equal(channels(sent.at(-1))[0][0][0], 3, "the counter only goes up");
});

it("resets every task of an objective, not only its first", () => {
  const { call } = setup();
  const out = [];
  const writer = { set: (row, change) => out.push(change.state) };
  new RowReports({ writer, world: { at: () => undefined } }, types, itemKey);
  const objective = {};
  const reset = (tasks) => call({ ...rowOf(3), tasks }, "reset", writer, [], { objective });
  assert.equal(reset([{}, {}, {}, {}]), true);
  reset([{}, {}, {}, {}]);
  reset([{}, {}, {}, {}]);
  assert.deepEqual(out, [{ slots: [1, 1, 1, 1], unk1: 1 }, { slots: [2, 2, 2, 2], unk1: 2 }, { slots: [1, 1, 1, 1], unk1: 3 }]);
  out.length = 0;
  call({ ...rowOf(3) }, "reset", writer, [], { objective: {} });
  assert.deepEqual(out, [{ slots: [1], unk1: 1 }], "an objective whose tasks are not known");
  assert.equal(call(rowOf(3), "add_squad", writer, [], { objective: {} }), undefined, "the rest is BullShcript's");
});

it("splits a squad's bodies over its cells as the content has them", () => {
  assert.deepEqual(overCells([1, 2], 3), [1, 2]);
  assert.deepEqual(overCells([2, 1], 6), [4, 2], "filled up again");
  assert.deepEqual([4, 5].map((n) => overCells([1, 2], n)), [[1, 3], [2, 3]], "never fewer of a kind than before");
  assert.deepEqual(overCells([1, 1, 1, 1], 1), [1, 0, 0, 0]);
  assert.deepEqual(overCells([0, 0], 2), [2, 0]);
  const squad = (state) => ({ kind: "squad", item: rowOf(1, 5), state });
  assert.deepEqual(splitSquad(squad({ wave: 0, bodies: 3 }), [1, 2]).state, { wave: 0, bodies: 3, roster: [1, 2] });
  assert.deepEqual(splitSquad(squad({ bodies: 0, killed: 1 }), [1, 2]).state, { bodies: 0, killed: 1, roster: [0, 0] }, "nobody, of every kind");
  for (const [other, cells] of [[{ bodies: 3, roster: [3, 0] }, [1, 2]], [{ wave: 0 }, [1, 2]], [{ bodies: null }, [1, 2]], [{ bodies: 3 }]]) {
    const change = squad(other);
    assert.equal(splitSquad(change, cells), change, "the script's own counts, no order yet, one cell");
  }
});

it("says with the lifetime where the party comes back", () => {
  const { commands } = setup();
  const out = [];
  const writer = { set: (row, change) => out.push(own.outgoing({ item: row, ...change }).state) };
  const own = new RowReports({ writer, world: { at: () => undefined } }, types, itemKey);
  const lifetime = (state) => own.outgoing({ kind: "lifetime", item: rowOf(16), state }).state;
  assert.deepEqual(lifetime({ state: 3 }), { state: 3 }, "never said: nothing of it");
  const self = { row: rowOf(16), types, writer };
  commands.set_respawn_point(self, [128, "0x6BD11A08"]);
  assert.deepEqual(out.at(-1), { state: 3, respawnPoint: { sliceSet: 128, name: 0x6bd11a08 } });
  assert.deepEqual(lifetime({ state: 5 }), { state: 5, respawnPoint: { sliceSet: 128, name: 0x6bd11a08 } }, "stays with it");
  commands.set_respawn_point(self, [144, "a_name"]);
  assert.equal(out.at(-1).respawnPoint.name, 7, "a name's hash");
  commands.clear_respawn_point(self);
  assert.deepEqual(out.at(-1), { state: 5, respawnPoint: null });
  commands.set_respawn_point({ row: rowOf(4), types, writer }, [128, "a_name"]);
  assert.equal(out.length, 3, "a row that is no lifetime");
});

it("does not send a hop-on whose filter the host cannot encode, and leaves the others to the verbs", () => {
  const verbs = [];
  const bs = { boundObjectOf: (value) => value, nativeRegistry: { rowVerb: (applies, handler) => verbs.push({ applies, handler }), verb: () => undefined } };
  installZoneVerbs(bs);
  const notes = [];
  const self = { row: rowOf(24), types, writer: { note: (n) => notes.push(n) } };
  const answer = (kind, method) => verbs.filter((v) => v.applies(self)).map((v) => v.handler(self, method, [{ objectRow: { filterPredicates: [{ kind }] } }])).find((a) => a !== undefined);
  assert.equal(answer("combatantType", "set_filter"), true);
  assert.equal(answer("playersOnTeam", "set_filter_once"), true);
  assert.equal(notes.length, 2);
  assert.equal(answer("allPlayers", "set_filter"), undefined);
});
