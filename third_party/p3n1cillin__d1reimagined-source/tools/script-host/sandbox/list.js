// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// The list of this world's rows, with a button for everything that can be done to one by hand.
import { $, act, app, button, el, isDoor, place } from "./common.js";

const KINDS = {
  step: "Steps", squad: "Squads", object: "Objects", volume: "Trigger volumes", trigger: "Triggers", console: "Consoles",
  door: "Doors and devices", sequence: "Sequences", film: "Films", objective: "Objectives",
};
let listed = new Map(); // row key -> its state label in the list

const inKind = (row, kind) => {
  if (kind === "trigger") return row.kind === "trigger" || row.kind === "monitor";
  if (kind === "console") return row.kind === "object" && (app.state.rows[row.key]?.usable || /console|interact|terminal|_use\b/i.test(row.name));
  if (kind === "door") return row.kind === "device" || (row.kind === "object" && /door|gate|barrier|device|^dm_|\.dm_/i.test(row.name));
  return row.kind === kind;
};

function label(row) {
  const s = app.state.rows[row.key];
  if (row.kind === "squad") return !s || s.s === "none" ? "not placed" : s.s === "alive" ? `alive ${s.alive}` : s.s;
  if (!s) return "";
  if (row.kind === "trigger") return s.fired ? "fired" : s.armed ? "armed" : "off";
  if (row.kind === "monitor") return s.inside ? `${s.inside} inside` : "empty";
  if (row.kind === "objective") return s.s;
  if (row.kind === "sequence" || row.kind === "film") return s.playing ? "playing" : "";
  const parts = [s.usable ? "usable" : s.present ? "there" : ""];
  if (s.position != null) parts.push(`at ${s.position}`);
  return parts.filter(Boolean).join(", ");
}


function actions(row, kind) {
  const key = row.key;
  if (row.kind === "squad") {
    const count = el("input", { type: "number", min: 1, max: 99, placeholder: "n", ariaLabel: `Count for ${row.name}` });
    return [button("Place squad", () => act("place", count.value ? { key, count: Number(count.value) } : { key })), count,
      button("Kill", () => act("kill", { key })), button("Remove", () => act("remove", { key }))];
  }
  if (row.kind === "trigger" || row.kind === "monitor") return [button("Fire", () => act("fire", { key }))];
  if (kind === "door") {
    const slider = el("input", { type: "range", min: 0, max: 1, step: 0.1, value: app.state.rows[key]?.position ?? 0, ariaLabel: `Position of ${row.name}` });
    slider.onchange = () => act("device", { key, position: Number(slider.value) });
    return [button("Open", () => act("device", { key, position: 1 })), button("Close", () => act("device", { key, position: 0 })), slider];
  }
  if (row.kind === "object") return [button("Use", () => act("use", { key }))];
  if (row.kind === "sequence") return [button("Play", () => act("sequence", { key })), button("Stop", () => act("stop", { key }))];
  if (row.kind === "film") return [button("Play", () => act("film", { key })), button("Finish", () => act("film_done", { key }))];
  if (row.kind === "objective") {
    return [button("Activate", () => act("objective", { key, to: "active" })), button("Complete", () => act("objective", { key, to: "complete" })),
      button("Clear", () => act("objective", { key, to: "clear" }))];
  }
  return [];
}


// While a running mission is watched, its squads come first: alive, then placed and gone, then the rest.
const rank = (s) => (s?.s === "alive" ? 0 : s && s.s !== "none" ? 1 : 2);
export const liveFirst = (rows, states) => [...rows].sort((a, b) => rank(states[a.key]) - rank(states[b.key]));
// Which squads stand where in that order: the list is redrawn only when this changes.
const ranks = (rows) => rows.map((r) => rank(app.state.rows[r.key])).join("");
let drawn = "";

export function drawList() {
  const kind = $("kind").value;
  const want = $("search").value.toLowerCase();
  listed = new Map();
  if (kind === "step") {
    $("list").replaceChildren(...app.state.phases.map((name, index) => el("li", { className: app.state.step?.index === index ? "selected" : "" },
      el("div", { className: "name" }, `${index}. ${name}`), el("div", { className: "actions" }, button("Jump here", () => act("phase", { index }))))));
    return;
  }
  const near = (r) => {
    const p = place(r.key);
    const at = app.state.player?.p;
    return p && at && Math.hypot(p[0] - at[0], p[1] - at[1]) <= 60;
  };
  let shown = app.rows.filter((r) => inKind(r, kind) && r.name.toLowerCase().includes(want) && (!$("near").checked || near(r)));
  if (app.map) shown.sort((a, b) => (place(a.key) ? 0 : 1) - (place(b.key) ? 0 : 1));
  if (app.live) shown = liveFirst(shown, app.state.rows);
  drawn = app.live ? ranks(app.rows) : "";
  $("list").replaceChildren(...shown.map((row) => {
    const tick = el("input", { type: "checkbox", checked: app.ticked.has(row.key), ariaLabel: `Draw ${row.name} on the map` });
    tick.onchange = () => {
      if (tick.checked) app.ticked.add(row.key);
      else app.ticked.delete(row.key);
      app.redraw();
    };
    const status = el("span", { className: "state", textContent: label(row) });
    listed.set(row.key, { status, row });
    const extra = [row.members?.join(", "), row.cells?.join("+"), app.map && !place(row.key) ? "no known place" : ""].filter(Boolean).join(" · ");
    const item = el("li", { className: row.key === app.selected ? "selected" : "", title: extra, onclick: (e) => e.target.tagName === "SPAN" && app.select(row.key) },
      el("div", { className: "name" }, tick, el("span", { textContent: row.name }), status),
      el("div", { className: "actions" }, ...actions(row, kind)));
    item.dataset.key = row.key;
    item.draggable = true;
    item.ondragstart = (e) => e.dataTransfer.setData("text/plain", row.key);
    return item;
  }));
  if (shown.length === 0) $("list").append(el("li", { textContent: app.state.world ? "none" : "open a world" }));
}

function refreshLabels() {
  for (const { status, row } of listed.values()) status.textContent = label(row);
}

export function initList() {
  $("kind").replaceChildren(...Object.entries(KINDS).map(([value, textContent]) => el("option", { value, textContent })));
  $("kind").value = "squad";
  $("kind").onchange = drawList;
  $("search").oninput = drawList;
  $("near").onchange = drawList;
  const tickWhere = (test) => {
    for (const row of app.rows) if (test(row)) app.ticked.add(row.key);
    drawList();
    app.redraw();
  };
  $("nearby").onclick = () => tickWhere((r) => {
    const p = place(r.key);
    const at = app.state.player?.p;
    return p && at && Math.hypot(p[0] - at[0], p[1] - at[1]) <= 40;
  });
  $("thisstep").onclick = () => tickWhere((r) => r.phase === app.state.step?.name);
  $("untick").onclick = () => {
    app.ticked.clear();
    drawList();
    app.redraw();
  };
}

// The consoles list follows what is usable now.
export function refreshList() {
  if (($("kind").value === "console" && app.rows.filter((r) => inKind(r, "console")).length !== listed.size) || (app.live && drawn !== ranks(app.rows))) drawList();
  for (const { status, row } of listed.values()) status.textContent = label(row);
}

export function showRow(key) {
  const row = app.rows.find((r) => r.key === key);
  if (row && !inKind(row, $("kind").value)) $("kind").value = row.kind === "monitor" ? "trigger" : row.kind === "device" ? "door" : row.kind;
  $("search").value = "";
  drawList();
  document.querySelector(`#list li[data-key="${CSS.escape(key)}"]`)?.scrollIntoView({ block: "nearest" });
}
