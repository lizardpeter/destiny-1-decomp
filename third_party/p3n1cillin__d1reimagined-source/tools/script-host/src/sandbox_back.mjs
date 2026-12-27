// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A finished run read back from its activity-host.log: which step ran when, which groups had members alive, where the
// players were reported (area monitors, triggers, slice sets). The log does not say what a script was waiting for, nor
// where the player stood.

const STAMP = /^(\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d(?:\.\d+)?Z)\s/;
const ROW = String.raw`0x([0-9a-f]{8})\/0x([0-9a-f]+)\/(\d+)`;
const key = (bundle, type, index) => `0x${bundle}/${Number.parseInt(type, 16)}/${index}`;

const LINES = [
  [/sidecar: script-host: phase (\S+)/, (m) => ({ kind: "step", name: m[1] })],
  [/sidecar: script-host: (ended|activity_complete)/, () => ({ kind: "end" })],
  [new RegExp(`squad ${ROW} live members \\d+ -> (\\d+)`), (m) => ({ kind: "squad", key: key(m[1], m[2], m[3]), count: Number(m[4]) })],
  [new RegExp(`player monitor ${ROW} count \\d+ -> (\\d+)`), (m) => ({ kind: "monitor", key: key(m[1], m[2], m[3]), count: Number(m[4]) })],
  [new RegExp(`player trigger ${ROW} reported`), (m) => ({ kind: "trigger", key: key(m[1], m[2], m[3]) })],
  [/client is now in slice set (\d+)/, (m) => ({ kind: "area", text: `slice set ${m[1]}`, set: Number(m[1]) })],
  [/control: "([^"]*)"/, (m) => ({ kind: "control", text: m[1] })],
  [/scripts report every player dead/, () => ({ kind: "wipe" })],
  [/(?:WARN|ERROR) .*sidecar: (.*)/, (m) => ({ kind: "error", text: m[1] })],
];

// [{ activity, world, seconds, events: [{ t, kind, … }] }]: one per scripted mission the log started.
export function parseLog(text) {
  const runs = [];
  let run;
  for (const raw of text.split("\n")) {
    const line = raw.replace(/\x1b\[[0-9;]*m/g, "");
    const stamp = STAMP.exec(line);
    if (!stamp) continue;
    const at = Date.parse(stamp[1]);
    const start = /script bridge: activity (\d+) is (\w+) .*starting its sidecar/.exec(line);
    if (start) {
      runs.push((run = { activity: Number(start[1]), world: start[2], start: at, seconds: 0, events: [], last: new Set() }));
      continue;
    }
    if (!run) continue;
    for (const [pattern, make] of LINES) {
      const m = pattern.exec(line);
      if (!m) continue;
      const event = make(m);
      // The same report from each member's connection counts once.
      const id = `${Math.floor(at / 1000)} ${JSON.stringify(event)}`;
      if (!run.last.has(id)) {
        run.last.add(id);
        run.seconds = Math.round((at - run.start) / 100) / 10;
        run.events.push({ t: run.seconds, ...event });
      }
      break;
    }
  }
  return runs.map(({ last, start, ...r }) => r);
}

// What stood at `t` seconds into the run.
export function stateAt(run, t) {
  const squads = new Map();
  const monitors = new Map();
  const triggers = new Set();
  let step = null;
  let area = null;
  for (const e of run.events) {
    if (e.t > t) break;
    if (e.kind === "step") step = e.name;
    else if (e.kind === "area") area = e.set;
    else if (e.kind === "squad") squads.set(e.key, e);
    else if (e.kind === "monitor") monitors.set(e.key, e);
    else if (e.kind === "trigger") triggers.add(e.name ?? e.key);
  }
  const standing = (map) => [...map.values()].filter((e) => e.count > 0).map(({ key: k, name, at, count }) => ({ key: k, name, at, count }));
  return { t, step, area, squads: standing(squads), inside: standing(monitors), triggers: [...triggers] };
}

const PROGRESS = new Set(["step", "squad", "monitor", "trigger", "area", "end"]);

// The longest stretch in which nothing happened, with what the running step's script waits on (`lines`: scriptLines).
export function hung(run, lines) {
  let from;
  let best;
  for (const e of run.events) {
    if (!PROGRESS.has(e.kind)) continue;
    if (from !== undefined && (!best || e.t - from > best.seconds)) best = { from, seconds: Math.round(e.t - from) };
    from = e.t;
  }
  if (!best) return undefined;
  const then = stateAt(run, best.from);
  const waits = [];
  for (const f of lines?.files ?? []) {
    if (!then.step || !f.file.includes(then.step)) continue;
    f.lines.forEach((l, i) => /sleep_until/.test(l) && waits.push({ file: f.file, line: i + 1, code: l.trim() }));
  }
  return { ...best, step: then.step, alive: then.squads.map((s) => s.name ?? s.key), waits };
}
