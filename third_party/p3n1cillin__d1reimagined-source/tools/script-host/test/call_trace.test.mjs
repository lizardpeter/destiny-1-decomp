// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// D1_SCRIPTS_TRACE_CALLS: the call trace is off by default, read once, and says a value only when it changes.
// Offline: the lines are BullShcript's own notes on made-up scripts; nothing here says what a hosted run prints.

import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { dirname, join } from "node:path";
import { after, before, describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript } from "../src/bullshcript.mjs";
import { CallTrace, TRACE_CAP, callTraceEnv } from "../src/call_trace.mjs";
import { Sidecar } from "../src/sidecar.mjs";
import { writeSyntheticDir } from "./synthetic.mjs";

const skip = findBullshcript() ? false : "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)";
const SIDECAR = join(dirname(fileURLToPath(import.meta.url)), "../src/sidecar.mjs");

describe("D1_SCRIPTS_TRACE_CALLS", () => {
  it("is off unless it is exactly 1", () => {
    assert.equal(callTraceEnv({}), false);
    assert.equal(callTraceEnv({ D1_SCRIPTS_TRACE_CALLS: "" }), false);
    assert.equal(callTraceEnv({ D1_SCRIPTS_TRACE_CALLS: "0" }), false);
    assert.equal(callTraceEnv({ D1_SCRIPTS_TRACE_CALLS: "1" }), true);
  });

  it("passes object, interact and squad lines with the row name and key, and nothing else", () => {
    const t = new CallTrace();
    assert.equal(t.pick("lua pf_sensor01._object t4#30 object present gen 1"), "trace: pf_sensor01._object t4#30 object present gen 1");
    assert.ok(t.pick("lua pf_sensor01._object t4#30 object absent gen 2 (delete_object)"));
    assert.ok(t.pick("lua pf_sensor01._object t4#30 interactable set_enabled_player_filter(pf_sensor01._object_filter)"));
    assert.ok(t.pick("lua pf_sensor01._activity_flag activity flag 0x6C824792 set"));
    assert.ok(t.pick("lua sq_march01 t1#30 bodies=4"));
    assert.ok(t.pick("lua squad 288128f1:30 alive 4 (reported)"));
    assert.ok(t.pick('lua thread main has waited 20 ticks on "enc.block_used()" - nothing it depends on is moving'));
    // not part of the trace: other notes, lines that are not Lua notes, and non-strings
    assert.equal(t.pick("lua print script startup"), undefined);
    assert.equal(t.pick("lua sq_march01:set_objective(obj_entrance_m01)"), undefined);
    assert.equal(t.pick("stub56578 x:y z"), undefined);
    assert.equal(t.pick(undefined), undefined);
  });

  it("passes a polled or counted value only when it changes", () => {
    const t = new CallTrace();
    const poll = (v) => t.pick(`lua pf_sensor01._use:is_active() -> ${v} (interaction)`);
    assert.ok(poll(false));
    for (let i = 0; i < 100; i++) assert.equal(poll(false), undefined, "a repeated poll says nothing");
    assert.ok(poll(true), "the change is said");
    assert.equal(poll(true), undefined);
    assert.ok(poll(false), "and back");
    const alive = (n) => t.pick(`lua squad 288128f1:30 alive ${n} (reported)`);
    assert.ok(alive(4));
    assert.equal(alive(4), undefined);
    assert.ok(alive(0));
    assert.ok(t.pick("lua squad 288128f1:35 alive 0 (reported)"), "another squad has its own last value");
    const flag = (w) => t.pick(`lua pf_sensor01._activity_flag activity flag 0x6C824792 ${w}`);
    assert.ok(flag("set"));
    assert.equal(flag("set"), undefined);
    assert.ok(flag("cleared"));
    assert.ok(flag("set"), "armed again");
  });

  it("stops at the cap and says so once", () => {
    const t = new CallTrace();
    let out = 0;
    for (let i = 0; i < TRACE_CAP + 50; i++) if (t.pick(`lua o${i} t4#${i} object present gen 1`) !== undefined) out += 1;
    assert.equal(out, TRACE_CAP + 1, "the cap and one note");
  });

  describe("in the sidecar", () => {
    it("sends nothing as a trace message when off, and trace messages (never on stdout) when on", () => {
      const off = [];
      const on = [];
      const log = { text: "lua sq_guard t1#2 bodies=2", type: "log" };
      new Sidecar({ env: {}, logLua: false, write: (m) => off.push(m) }).send(log);
      new Sidecar({ env: { D1_SCRIPTS_TRACE_CALLS: "1" }, logLua: false, write: (m) => on.push(m) }).send(log);
      assert.deepEqual(off, [], "Lua notes stay off the wire and nothing is traced");
      assert.deepEqual(on, [{ text: "trace: sq_guard t1#2 bodies=2", type: "trace" }]);
    });

    it("reads the knob once, at construction", () => {
      const env = { D1_SCRIPTS_TRACE_CALLS: "1" };
      const out = [];
      const sidecar = new Sidecar({ env, logLua: false, write: (m) => out.push(m) });
      env.D1_SCRIPTS_TRACE_CALLS = "";
      sidecar.send({ text: "lua sq_guard t1#2 bodies=2", type: "log" });
      assert.equal(out.length, 1);
    });
  });

  describe("in the sidecar process", { skip }, () => {
    let dir;
    before(() => {
      dir = writeSyntheticDir();
    });
    after(() => dir?.cleanup());

    const run = (env) => {
      const ticks = Array.from({ length: 400 }, (_, i) => ({ now: i + 1, type: "tick" }));
      const input = [
        { activity: "test_cine", build: "56578", proto: 1, scripts_dir: dir.dir, type: "hello" },
        { type: "start" },
        { key: "1", type: "player_spawned" },
        ...ticks,
        { type: "end" },
      ].map((l) => JSON.stringify(l)).join("\n");
      const r = spawnSync(process.execPath, [SIDECAR], {
        encoding: "utf8",
        env: { ...process.env, D1_AH_SCRIPTS_ASSIST: "1", D1_SCRIPT_HOST_LOG: "", D1_SCRIPTS_TRACE_CALLS: "", ...env },
        input: `${input}\n`,
      });
      assert.equal(r.status, 0, r.stderr);
      return r;
    };

    it("is silent when off", () => {
      const r = run({});
      assert.ok(!/script-host: trace/.test(r.stderr), r.stderr);
      assert.ok(r.stderr.includes("script-host: phase "), "the phase line is there");
    });

    it("prints the squad's placement once, next to the phase line, and puts nothing on stdout", () => {
      const r = run({ D1_SCRIPTS_TRACE_CALLS: "1" });
      const trace = r.stderr.split("\n").filter((l) => l.startsWith("script-host: trace: "));
      assert.ok(trace.some((l) => /sq_guard t1#\d+ bodies=2$/.test(l)), r.stderr);
      assert.equal(trace.filter((l) => /sq_guard t1#\d+ bodies=/.test(l)).length, 1, "placed once, said once");
      assert.ok(trace.length < 40, `no line per tick (${trace.length} lines over 400 ticks)`);
      assert.equal(new Set(trace).size >= trace.length - 3, true, "no run of repeated lines");
      assert.ok(!r.stdout.includes('"type":"trace"'), "the trace is not a protocol message");
      assert.ok(r.stderr.includes("script-host: phase "), "the phase line is still there");
    });
  });
});
