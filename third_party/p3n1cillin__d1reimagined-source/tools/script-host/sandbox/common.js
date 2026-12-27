// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// What the page's modules share: the DOM helpers, the server calls and the current state.
export const $ = (id) => document.getElementById(id);
export const el = (tag, props = {}, ...children) => {
  const node = Object.assign(document.createElement(tag), props);
  node.append(...children);
  return node;
};
export const button = (text, run, more = {}) => el("button", { type: "button", textContent: text, onclick: run, ...more });
export const select = (options, value, change, label) => {
  const node = el("select", { ariaLabel: label }, ...options.map(([v, text, why]) => el("option", { value: v, textContent: text, disabled: Boolean(why), title: why ?? "" })));
  node.value = value;
  node.onchange = () => change(node.value);
  return node;
};

export const app = {
  state: { world: null, rows: {}, phases: [], findings: [], timeline: [] },
  live: null, // /api/live while the Live switch is on
  rows: [], // /api/rows
  map: null, // /api/map
  note: "", // why the last "Make the map" made no level
  selected: null, // row key
  ticked: new Set(), // row keys drawn
  redraw: () => {}, // the view in front
  select: () => {},
};

export const say = (text) => { $("status").textContent = text; };

export async function api(path, body) {
  try {
    const res = await fetch(path, body === undefined ? undefined : { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
    if (res.status === 204) return null;
    const answer = await res.json();
    if (!res.ok) {
      say(answer.error);
      return null;
    }
    return answer;
  } catch {
    say("the sandbox server does not answer");
    return null;
  }
}
export async function act(verb, more = {}) {
  if (!app.live) return api("/api/do", { do: verb, ...more });
  // A running game: the same buttons, as far as the game takes them.
  const word = { remove: "clear", fire: "trigger" }[verb] ?? verb;
  if (!app.live.control) return say("live: start the sandbox with --control FILE to act in the game");
  try {
    const res = await fetch("/api/live/do", { method: "POST", headers: { "Content-Type": "application/json", "X-D1-Token": app.live.token }, body: JSON.stringify({ do: word, ...more, instance: app.live.id }) });
    const answer = await res.json();
    say(res.ok ? `live: sent "${answer.line}" (the host needs D1_SANDBOX=1)` : answer.error);
  } catch {
    say("the sandbox server does not answer");
  }
  return undefined;
}

export const place = (key) => {
  const known = app.map?.rows?.[key];
  return known?.places?.[0]?.p ?? known?.box?.c ?? (known?.volume ? app.map.rows[known.volume]?.box?.c : undefined);
};
export const boxOf = (key) => {
  const known = app.map?.rows?.[key];
  return known?.box ?? (known?.volume ? app.map.rows[known.volume]?.box : undefined);
};
export const isDoor = (name) => /door|gate|barrier|device|^dm_|\.dm_/i.test(name);
// The corners of a trigger box seen from above.
export const corners = (box) => {
  const a = ((box.yaw ?? 0) * Math.PI) / 180;
  return box.poly ?? [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([i, j]) => [
    box.c[0] + i * box.h[0] * Math.cos(a) - j * box.h[1] * Math.sin(a), box.c[1] + i * box.h[0] * Math.sin(a) + j * box.h[1] * Math.cos(a)]);
};
