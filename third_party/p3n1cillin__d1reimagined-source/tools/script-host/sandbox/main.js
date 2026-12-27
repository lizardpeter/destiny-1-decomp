// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
import { $, act, api, app, el, place, say } from "./common.js";
import { plain } from "./draft_ops.js";
import { initList, refreshList, drawList, showRow } from "./list.js";
import * as map2d from "./map2d.js";
import { checkChange, exportPatch, dropRow, editor, follow, markRunning, openMission, render, renderInspector, takeApart, undo } from "./strip.js";
import { createView3d } from "./view3d.js";

const view3d = createView3d($("view3d"), { drop: (key) => dropRow(key) });
let loaded = null;
let loading;

const front = () => ($("view").value === "3d" && view3d ? view3d : map2d);
app.redraw = () => front().draw();
app.select = (key) => {
  app.selected = key;
  showRow(key);
  renderInspector();
  if (front() === view3d) view3d.focus(key);
  else map2d.draw();
};

// ---- The right column and the top bar ---------------------------------------------------------------------------

const line = (e) => el("li", {}, el("span", { className: "time", textContent: `${e.t} s` }), e.text);
const detail = (f) => Object.entries(f).filter(([k]) => !["finding", "text", "t"].includes(k))
  .map(([k, v]) => `${k}: ${k === "waits" ? v.map((w) => w.on).join("; ") : [v].flat().join(", ")}`).join(" | ");

// The spoken lines, films and goals of the last seconds, over the view.
function captions() {
  const now = app.state.t ?? 0;
  const said = app.state.timeline.filter((e) => now - e.t <= 8 && /^(line or sequence|objective (active|incoming|complete)|film)/.test(e.text)).slice(-3);
  $("captions").replaceChildren(...said.map((e) => el("div", { textContent: `${e.t} s  ${e.text}` })));
}

function panels() {
  const { state } = app;
  const why = state.why ?? [];
  $("step").textContent = state.step ? `Step ${state.step.index}: ${state.step.name}` : "No step";
  $("waits").replaceChildren(...(why.length ? why.map((w) => el("li", {}, plain(w.on), el("small", { textContent: `${w.thread}: ${w.on}${w.rows.length ? ` | ${w.rows.join("; ")}` : ""}` })))
    : [el("li", { textContent: "nothing" })]));
  $("findings").replaceChildren(...state.findings.slice(-50).map((f) => el("li", {},
    el("span", { className: "time", textContent: `${f.t} s` }), `${f.finding}: ${f.text}`, el("small", { textContent: detail(f) }))));
  if (state.findings.length === 0) $("findings").append(el("li", { textContent: "none so far" }));
  $("timeline").replaceChildren(...state.timeline.slice(-100).reverse().map(line));
  captions();
  $("play").textContent = state.playing ? "Pause" : "Play";
  $("speed").value = state.speed ?? 1;
  $("auto").checked = Boolean(state.auto);
  $("fight").checked = state.fight !== false;
  if (document.activeElement !== $("party")) $("party").value = state.party ?? 1;
  if (document.activeElement !== $("phase")) $("phase").value = state.step?.index ?? 0;
  // While live, the line keeps what the last button said.
  if (state.world && !app.live) {
    say(`${state.world}${state.draft ? ` (draft ${state.draft})` : ""} | ${state.t} s | ${state.outcome ?? (state.playing ? "running" : "paused")}${state.standIn ? " | stand-in rows, no content export" : ""}`);
  }
  markRunning();
}

function height() {
  $("height").disabled = !$("slice").checked;
  view3d?.cut($("slice").checked ? Number($("height").value) : null);
  app.redraw();
}

function switchView() {
  const three = $("view").value === "3d" && Boolean(view3d);
  $("view3d").hidden = !three;
  $("map").hidden = three;
  for (const id of ["camera", "layer", "area"]) $(id).disabled = !three;
  app.redraw();
}

// What the 3D view lacks, in one line with the command that makes it.
async function setup(geometry = "none") {
  const info = (await api("/api/setup")) ?? {};
  const world = app.state.world;
  const byLauncher = info.launcher?.state === "ready";
  let text = "";
  if (info.runtime === false) text = "The script runtime is missing, so no mission can run: build BullShcript and set D1_TIGER_DIR (docs/SANDBOX.md).";
  else if (!world) text = "";
  else if (!info.bundles) text = "No game data: missions run with stand-in rows and no 3D. Export your own copy (docs/SANDBOX.md), then start again with D1_BUNDLES_DIR set.";
  else if (byLauncher && !app.map) text = "";
  else if (!app.map) text = `No map for this world. Make it: python tools/ps4_setup/d1-sandbox-map.py ${world}`;
  else if (geometry !== "level") text = app.note || (info.geometry ? `No level geometry: walk map only. Make it: ${info.geometry.replace("WORLD", world)}` : "");
  $("nomap").textContent = text;
  const missing = Boolean(world && info.bundles && (!app.map || (view3d && geometry !== "level")));
  $("makemap").hidden = !missing;
  // Started by the launcher, a world's map is made by itself the first time; the button is then for trying again.
  if (byLauncher) $("makemap").textContent = "Try again";
  if (byLauncher && missing && !made.has(world)) {
    made.add(world);
    makeMap();
  }
}
const made = new Set();

async function makeMap() {
  $("makemap").hidden = true;
  say(app.map ? "Making the level…" : "Making the map…");
  const answer = await api("/api/make", { world: app.state.world });
  if (!answer) {
    $("makemap").hidden = false;
    return;
  }
  app.note = answer.note ?? "";
  await act("restart");
}

// Started by the launcher: the page waits, saying what happens, while the player's copy is read.
let waited = false;
async function launcher() {
  const at = (await api("/api/setup"))?.launcher;
  if (!at) return;
  $("setup").hidden = at.state === "ready";
  $("setupline").textContent = at.line;
  $("retry").hidden = at.state !== "failed";
  if (at.state !== "ready") {
    waited = true;
    setTimeout(launcher, 1000);
  } else if (waited) location.reload();
}

// ---- Updates --------------------------------------------------------------------------------------------------------

async function load() {
  app.map = await api("/api/map");
  app.rows = (await api("/api/rows")) ?? [];
  app.ticked.clear();
  app.selected = null;
  $("phase").replaceChildren(...app.state.phases.map((name, i) => el("option", { value: i, textContent: `${i}. ${name}` })));
  map2d.reset();
  if (app.state.world) $("world").value = app.state.world;
  drawList();
  panels();
  const geometry = view3d ? await view3d.load() : "none";
  if (view3d) {
    $("layer").value = view3d.layered() ? "level" : "walk";
    view3d.choose("layer", $("layer").value);
    $("area").replaceChildren(...["all", ...view3d.areas()].map((a) => el("option", { value: a, textContent: a === "all" ? "All" : a === "area_0" ? "shared" : a.replace("set_", "set ") })));
  }
  await setup(geometry);
  const { world, draft } = app.state;
  const shown = editor.mission?.draft;
  if (world && (shown?.world !== world || Boolean(draft) !== editor.editing || (draft && shown.name !== draft))) await openMission(world, draft ?? undefined);
  else render();
  app.redraw();
}

let pending = false;
function refresh() {
  if (pending) return;
  pending = true;
  requestAnimationFrame(() => {
    pending = false;
    panels();
    refreshList();
    app.redraw();
  });
}

new EventSource("/api/events").onmessage = (message) => {
  const event = JSON.parse(message.data);
  // While a running game is shown, the simulation only serves to read a world's map and rows.
  if (app.live) {
    const id = `${event.world} ${event.run} ${event.draft}`;
    if (event.type === "state" && id !== loaded && event.world) {
      loaded = id;
      app.state = { ...app.state, world: event.world, phases: event.phases ?? [] };
      loading = load();
    }
    return;
  }
  if (event.type === "state") {
    const id = `${event.world} ${event.run} ${event.draft}`;
    app.state = { rows: {}, phases: [], findings: [], timeline: [], ...event };
    if (id !== loaded && event.world) {
      loaded = id;
      loading = load();
    } else refresh();
    return;
  }
  const { state } = app;
  if (event.type === "row") {
    if (event.key === "player") {
      if (state.player) state.player.p = event.state.p;
    } else if (event.state) state.rows[event.key] = event.state;
    else delete state.rows[event.key];
  } else if (event.type === "log") state.timeline.push(event);
  else return;
  state.t = event.t;
  refresh();
};

async function drafts() {
  const list = (await api("/api/drafts")) ?? [];
  $("drafts").replaceChildren(el("option", { value: "", textContent: "Open draft..." }), ...list.map((d) => el("option", { value: d.name, textContent: `${d.name} (${d.world})` })));
}

// ---- Live -------------------------------------------------------------------------------------------------------

// The state file's lists as the page's own rows.
function liveState(live) {
  const s = live.state;
  const rows = {};
  for (const q of s.squads) rows[q.key] = { s: q.alive > 0 ? "alive" : "placed", alive: q.alive, want: q.placed };
  for (const o of s.objects) rows[o.key] = { present: o.present, usable: o.usable, position: o.position ?? undefined };
  for (const t of s.triggers) rows[t.key] = { armed: t.armed, fired: t.fired };
  for (const m of s.monitors) rows[m.key] = { ...rows[m.key], inside: m.count > 0 };
  // The marker stands where the map has its row.
  for (const o of s.objectives) {
    const marker = o.markerKey ? (place(o.markerKey) ?? null) : null;
    rows[o.key] = { s: o.state, marked: Boolean(o.markerKey), marker };
  }
  const now = Math.round(s.t / 1000);
  return {
    world: s.world, rows, phases: app.state.phases, findings: [], timeline: [], player: null, t: 0, playing: false,
    step: { index: s.phase.index, name: s.phase.name },
    why: s.waits.map((w) => ({ thread: w.thread, on: w.on, rows: [`for ${Math.max(0, now - w.since)} s`] })),
  };
}

let opening = null;
let looked = null; // the world whose first living group the view has gone to
let followed = null; // "world/phase" the strip has been moved to: once a change, so the user can look elsewhere
// There is no player to centre on: the first group standing, in the current step's order.
function lookAtLive() {
  const at = app.live?.state?.squads.map((q) => q.alive > 0 && place(q.key)).find(Boolean);
  if (at) view3d?.look(at);
  return Boolean(at);
}
async function poll() {
  if (!$("live").checked) return;
  const picked = $("liveof").value;
  const answer = (await api(`/api/live${picked ? `?id=${encodeURIComponent(picked)}` : ""}`));
  if (!$("live").checked) return;
  const note = $("livenote");
  if (!answer) {
    note.textContent = "start the sandbox with --state FOLDER to see a running game";
  } else {
    app.live = answer;
    const running = answer.instances ?? [];
    // A mission that is gone is let go of: the newest is shown again.
    const ids = running.map((i) => i.id).join(" ");
    if ($("liveof").dataset.ids !== ids) {
      $("liveof").dataset.ids = ids;
      $("liveof").replaceChildren(...running.map((i) => el("option", { value: i.id, textContent: `${i.world} (${i.id.split(".").at(-2)})` })));
    }
    $("liveof").value = answer.id ?? "";
    $("liveof").hidden = running.length < 2;
    const s = answer.state;
    if (!s) note.textContent = "no running mission has written its state yet";
    else {
      const stale = answer.age > answer.stale;
      const wait = s.waits.find((w) => w.thread === "main") ?? s.waits[0];
      note.textContent = [`${stale ? "STALE, " : ""}picture ${(answer.age / 1000).toFixed(1)} s old${answer.control ? "" : ", looking only"}`,
        `step ${s.phase.index}: ${s.phase.name}`, `waits on ${wait ? wait.on : "nothing"}`].join(" | ");
      if (app.state.world !== s.world && opening !== s.world) {
        opening = s.world;
        await api("/api/open", { world: s.world });
      } else if (app.state.world === s.world) {
        app.state = liveState(answer);
        refresh();
        await loading;
        const at = `${s.world}/${s.phase.name}`;
        if (followed !== at && editor.mission?.draft.world === s.world && follow(s.phase.name)) {
          followed = at;
          if ($("kind").value === "step") drawList();
        }
        if (looked !== s.world && lookAtLive()) looked = s.world;
      }
    }
  }
  setTimeout(poll, 500);
}
$("live").onchange = () => {
  opening = looked = followed = null;
  $("liveof").replaceChildren();
  $("liveof").dataset.ids = "";
  $("liveof").hidden = true;
  say($("live").checked ? "live" : "");
  $("livenote").textContent = "";
  for (const id of ["play", "speed", "restart", "auto", "fight", "party", "wipe"]) $(id).disabled = $("live").checked;
  for (const b of document.querySelectorAll("[data-advance]")) b.disabled = $("live").checked;
  if ($("live").checked) {
    act("pause");
    app.live = { control: false };
    poll();
  } else {
    app.live = null;
    // The simulation was left as it was.
    api("/api/do", { do: "pause" });
  }
};

$("liveof").onchange = () => { looked = null; };
$("open").onclick = () => api("/api/open", { world: $("world").value });
$("play").onclick = () => act(app.state.playing ? "pause" : "play");
$("speed").onchange = () => act("speed", { x: Number($("speed").value) });
for (const b of document.querySelectorAll("[data-advance]")) b.onclick = () => act("advance", { seconds: Number(b.dataset.advance) });
$("restart").onclick = () => act("restart");
$("auto").onchange = () => act("auto", { on: $("auto").checked });
$("fight").onchange = () => act("fight", { on: $("fight").checked });
$("party").onchange = () => act("party", { count: Number($("party").value) });
$("wipe").onclick = () => act("wipe");
$("phase").onchange = () => act("phase", { index: Number($("phase").value) });
$("copy").onclick = async () => {
  await navigator.clipboard.writeText(app.state.findings.map((f) => JSON.stringify({ world: app.state.world, ...f })).join("\n"));
  say(`${app.state.findings.length} findings copied`);
};
$("view").onchange = switchView;
$("camera").onchange = () => view3d.setMode($("camera").value);
$("layer").onchange = () => view3d.choose("layer", $("layer").value);
$("area").onchange = () => view3d.choose("area", $("area").value);
$("slice").onchange = height;
$("height").oninput = height;
$("centre").onclick = () => (front() !== view3d ? map2d.centre() : (app.live && lookAtLive()) || view3d.frame());
$("makemap").onclick = makeMap;
$("retry").onclick = () => api("/api/retry", {});

// ---- Problems ---------------------------------------------------------------------------------------------------

// Opens the problem's world if another is shown, then looks at the spot.
async function showProblem(p) {
  if (app.state.world !== p.world) {
    $("world").value = p.world;
    await api("/api/open", { world: p.world });
    // Its state comes by the event stream; then its map is read.
    for (let i = 0; i < 100 && app.state.world !== p.world; i++) await new Promise((done) => setTimeout(done, 100));
    await loading;
  }
  if (p.key) app.select(p.key);
  else if (p.at && front() === view3d) view3d.look(p.at);
}

async function problems(world) {
  $("checknote").textContent = world ? "Running the mission twice in the simulation…" : "";
  $("problems").replaceChildren();
  const found = await api(world ? `/api/problems?world=${encodeURIComponent(world)}` : "/api/problems");
  if (!found) {
    $("checknote").textContent = world ? "" : "No list over all missions yet. Make it with: node tools/script-host/tools/sandbox-cli.mjs check --all";
    return;
  }
  const worlds = found.worlds ?? [found];
  const list = worlds.flatMap((w) => w.problems);
  $("checknote").textContent = [`${list.length} listed`, ...(world ? found.skipped : []), ...found.notChecked ?? []].join("; ");
  const item = (p) => {
    const button = el("button", { textContent: "Show", disabled: !p.key && !p.at });
    button.onclick = () => showProblem(p);
    return el("li", {}, button, ` ${p.sure}: ${p.text}`, el("small", { textContent: `${p.world} | ${p.file ? `${p.file}:${p.line}` : "no line"}` }));
  };
  const onPurpose = list.filter((p) => p.likely);
  $("problems").replaceChildren(...list.filter((p) => !p.likely).slice(0, 500).map(item));
  if (onPurpose.length > 0) {
    $("problems").append(el("li", {}, el("details", {}, el("summary", { textContent: `probably on purpose (${onPurpose.length})` }),
      el("ul", {}, ...onPurpose.slice(0, 500).map(item)))));
  }
}
$("check").onclick = () => app.state.world && problems(app.state.world);
$("checkall").onclick = () => problems();
$("takeapart").onclick = async () => {
  const name = window.prompt("Name of the draft (a-z, 0-9, -)", `${app.state.world}-edit`.replaceAll("_", "-").slice(0, 32));
  if (!name || !(await takeApart(name))) return;
  await drafts();
  await api("/api/open", { draft: name });
};
$("drafts").onchange = async () => {
  const name = $("drafts").value;
  if (!name) return;
  say("opening the draft...");
  if (await api("/api/open", { draft: name })) await openMission(undefined, name);
};
$("playdraft").onclick = async () => {
  if (await api("/api/open", { draft: editor.mission.draft.name })) act("play");
};
$("export").onclick = async () => {
  const answer = await api("/api/export", { draft: editor.mission.draft.name });
  if (answer) window.alert(`Exported as the mod "${answer.mod}" to\n${answer.folder}`);
};
$("checkchange").onclick = () => checkChange();
$("exportpatch").onclick = () => exportPatch();
$("undo").onclick = () => undo();
$("redo").onclick = () => undo(true);
document.addEventListener("keydown", (e) => {
  if (!(e.ctrlKey || e.metaKey) || /^(INPUT|TEXTAREA)$/.test(e.target.tagName)) return;
  if (e.key === "z") undo(e.shiftKey);
  else if (e.key === "y") undo(true);
  else return;
  e.preventDefault();
});

initList();
if (!view3d) {
  $("view").value = "map";
  $("view").disabled = true;
}
switchView();
render();
launcher();
setup();
drafts();
api("/api/worlds").then((worlds) => {
  $("world").replaceChildren(...(worlds ?? []).map((w) => el("option", { value: w.world, textContent: `${w.name} (${w.world})${w.map ? "" : ", no map"}` })));
  if (app.state.world) $("world").value = app.state.world;
});
