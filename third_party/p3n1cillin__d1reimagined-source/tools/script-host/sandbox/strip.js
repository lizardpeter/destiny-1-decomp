// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission as steps along the bottom, and the settings of the step picked. A draft can be changed; the world's own
// mission is read-only until it is taken apart.
import { $, act, api, app, button, el, say, select } from "./common.js";
import * as ops from "./draft_ops.js";

const TRACKS = [["goals", "Goal"], ["squads", "Enemies"], ["triggers", "Triggers"], ["objects", "Consoles, doors"], ["lines", "Talk, music"], ["films", "Films"]];
const TRACK_OF = { squad: "squads", objective: "goals", sequence: "lines", film: "films", object: "objects", trigger: "triggers", member: "squads" };

export const editor = { mission: null, editing: false, step: null, past: [], future: [], check: null, open: new Set() };
let saving = Promise.resolve();

export async function openMission(world, draft) {
  const mission = await api(`/api/mission?${draft ? `draft=${encodeURIComponent(draft)}` : `world=${encodeURIComponent(world)}`}`);
  Object.assign(editor, { mission, editing: Boolean(draft && mission), past: [], future: [], check: null });
  if (mission && !ops.allSteps(mission.draft).some((s) => s.step.id === editor.step)) editor.step = ops.allSteps(mission.draft)[0]?.step.id;
  render();
}

function save(draft) {
  editor.mission = { ...editor.mission, draft, stale: true }; // the server's answer brings the rest up to date
  editor.check = null; // it was of the draft before this one
  render();
  saving = saving.then(async () => {
    const answer = await api("/api/draft", { draft });
    if (!answer || editor.mission.draft !== draft) return;
    editor.mission = answer;
    say(answer.warnings.length ? `saved, ${answer.warnings.length} warnings` : "saved");
    render();
  });
  return saving;
}

// One change of the draft, with undo.
export function change(edit) {
  if (!editor.editing) return say("take the mission apart first: the world's own mission is read-only");
  const before = editor.mission.draft;
  let next;
  try {
    next = edit(before);
  } catch (error) {
    return say(error.message);
  }
  editor.past.push(before);
  editor.future = [];
  return save(next);
}

export function undo(redo = false) {
  const [from, to] = redo ? [editor.future, editor.past] : [editor.past, editor.future];
  if (!editor.editing || from.length === 0) return;
  to.push(editor.mission.draft);
  save(from.pop());
}

export async function takeApart(name) {
  if (!editor.mission) return say("open a world first");
  const answer = await api("/api/draft", { draft: { ...editor.mission.draft, name, title: name } });
  if (!answer) return undefined;
  Object.assign(editor, { mission: answer, editing: true, past: [], future: [] });
  render();
  return true;
}

// What the draft changes, as a patch for whoever writes the mission's generator.
export async function exportPatch() {
  await saving;
  const res = await fetch(`/api/patch?draft=${encodeURIComponent(editor.mission.draft.name)}`);
  if (!res.ok) return say((await res.json()).error);
  const link = el("a", { href: URL.createObjectURL(await res.blob()), download: `${editor.mission.draft.world}-${editor.mission.draft.name}.patch` });
  link.click();
  URL.revokeObjectURL(link.href);
  return say("patch saved to your downloads");
}

export async function checkChange() {
  await saving;
  const draft = editor.mission.draft;
  say("checking your change (the world's own mission is run too)...");
  const answer = await api("/api/check", { draft: draft.name });
  if (!answer || editor.mission.draft !== draft) return;
  editor.check = answer;
  say(answer.problems.length ? `${answer.problems.length} new problem(s)` : "the check found nothing new");
  render();
}

// ---- What a row becomes when it is dropped on a step ----------------------------------------------------------------

export function dropRow(key, id = editor.step) {
  const row = app.rows.find((r) => r.key === key);
  if (!row) return;
  if (row.declare?.reason) return say(`${row.name}: ${row.declare.reason}`);
  const found = ops.allSteps(editor.mission?.draft ?? { phases: [] }).find((s) => s.step.id === id);
  if (!found) return say("pick a step first");
  if (row.declare.phase && row.declare.phase !== found.phase) return say(`${row.name} belongs to ${row.declare.phase} and only its steps can use it`);
  const name = row.declare.name;
  const wait = (type) => ({ wait: { mode: "all", conds: [{ type, row: name }] } });
  const item = {
    squad: { do: { verb: "place", row: name } },
    trigger: wait("reach"),
    object: app.state.rows[key]?.usable || /console|interact|terminal|_use\b|scan/i.test(row.name) ? wait("use") : { do: { verb: "create", row: name } },
    device: { do: { verb: "open", row: name } },
    sequence: { do: { verb: "line", row: name } },
    film: { do: { verb: "film", row: name } },
    objective: { do: { verb: "goal", row: name } },
  }[row.kind];
  if (!item) return say(`a ${row.kind} row is not something a step can do`);
  return change((d) => ops.addItem(d, id, item));
}

// ---- The strip ------------------------------------------------------------------------------------------------------

// What a step touches, by track.
function tracks(step) {
  const out = Object.fromEntries(TRACKS.map(([k]) => [k, new Set()]));
  for (const item of step.items) {
    const kind = item.do && ops.VERBS[item.do.verb].kind;
    if (kind) out[TRACK_OF[kind]].add(item.do.row);
    for (const c of item.wait?.conds ?? []) if (c.row) out[TRACK_OF[ops.CONDITIONS[c.type].kind]]?.add(c.row);
    for (const [track, names] of Object.entries(editor.mission.uses[item.id] ?? {})) for (const n of names) out[track]?.add(n);
  }
  return out;
}

const hasStep = (id, phase) => editor.mission.draft.phases.find((p) => p.phase === phase)?.steps.some((s) => s.id === id);
// The step the draft's script last named; a phase that says nothing runs as its first step.
const running = (phase, step) => app.state.step?.name === phase && step.id === (hasStep(app.state.draftStep, phase) ? app.state.draftStep : editor.mission.draft.phases.find((p) => p.phase === phase)?.steps[0]?.id);

function goTo(phase) {
  const index = app.state.phases.indexOf(phase);
  if (index < 0) return say("this step is switched off in what runs now");
  say(index ? "playing up to this step..." : "starting over...");
  return act("goto", { phase: index });
}

function block(phase, { step }) {
  const warns = editor.mission.warnings.filter((w) => w.step === step.id);
  const node = el("li", { className: ["step", step.id === editor.step ? "selected" : "", step.off ? "off" : "", running(phase, step) ? "running" : ""].join(" "), draggable: editor.editing });
  node.dataset.step = step.id;
  node.append(button(step.title, () => pick(step.id), { className: "title", title: phase }),
    button("Go", () => goTo(phase), { title: "Play up to here", ariaLabel: `Go to ${step.title}` }));
  if (warns.length) node.append(el("span", { className: "warn", textContent: `${warns.length} !`, title: warns.map((w) => w.text).join("\n") }));
  const by = tracks(step);
  for (const [key, title] of TRACKS) {
    const names = [...by[key]].filter(Boolean);
    if (names.length === 0) continue;
    node.append(el("div", { className: "track", title: names.join("\n") }, el("b", { textContent: title }), ` ${names.slice(0, 3).join(", ")}${names.length > 3 ? ` +${names.length - 3}` : ""}`));
  }
  node.ondragstart = (e) => e.dataTransfer.setData("application/x-step", step.id);
  node.ondragover = (e) => e.preventDefault();
  node.ondrop = (e) => {
    e.preventDefault();
    const moved = e.dataTransfer.getData("application/x-step");
    if (moved) change((d) => ops.moveStep(d, moved, step.id));
    else dropRow(e.dataTransfer.getData("text/plain"), step.id);
  };
  return node;
}

export function renderStrip() {
  const list = $("strip");
  if (!editor.mission) return list.replaceChildren(el("li", { textContent: "open a world to see its mission as steps" }));
  const { draft, phases } = editor.mission;
  const scroll = list.scrollLeft;
  list.replaceChildren(...draft.phases.map((p) => {
    const head = el("div", { className: "phase" }, el("span", { textContent: p.phase, title: p.phase }));
    if (editor.editing) {
      head.append(button("<", () => change((d) => ops.movePhase(d, p.phase, -1)), { ariaLabel: `Move ${p.phase} earlier` }),
        button(">", () => change((d) => ops.movePhase(d, p.phase, 1)), { ariaLabel: `Move ${p.phase} later` }));
    }
    if (phases.find((x) => x.phase === p.phase)?.editable === false) head.append(el("small", { textContent: "script cannot be taken apart" }));
    return el("li", { className: "group" }, head, el("ol", {}, ...ops.allSteps({ phases: [p] }).map((s) => block(p.phase, s))));
  }));
  list.scrollLeft = scroll;
}

// Which step runs now, without rebuilding the strip.
export function markRunning() {
  if (!editor.mission) return;
  for (const p of editor.mission.draft.phases) {
    for (const step of p.steps) document.querySelector(`#strip li[data-step="${step.id}"]`)?.classList.toggle("running", Boolean(running(p.phase, step)));
  }
}

function pick(id) {
  editor.step = id;
  app.selected = null;
  render();
}

// ---- Settings of the step picked ------------------------------------------------------------------------------------

// A new step after `id`, and it is the one picked.
function addStep(id, template) {
  const before = new Set(ops.allSteps(editor.mission.draft).map((s) => s.step.id));
  change((d) => {
    const next = ops.addStep(d, id, template);
    editor.step = ops.allSteps(next).find((s) => !before.has(s.step.id)).step.id;
    return next;
  });
}

// The rows a condition or action of this phase can name.
function choices(kind, phase) {
  const out = [["", "(pick one)"]];
  for (const row of app.rows) {
    if (row.declare?.phase && row.declare.phase !== phase) continue;
    const name = row.declare?.name ?? row.name;
    if (kind === "member") {
      if (row.kind === "squad" && !row.declare?.reason) for (const m of row.members ?? []) out.push([`${name}__${m}`, `${name}__${m}`]);
    } else if (row.kind === kind || (kind === "object" && row.kind === "device")) out.push([name, name, row.declare?.reason]);
  }
  return out;
}

const rowSelect = (kind, phase, value, put) => {
  const options = choices(kind, phase);
  // A name the open world does not list stays visible.
  if (value && !options.some(([v]) => v === value)) options.push([value, value]);
  return select(options, value ?? "", put, "Row");
};

const number = (value, label, put, max = 3600) => {
  const node = el("input", { type: "number", min: 0, max, value, ariaLabel: label });
  node.onchange = () => put(Number(node.value));
  return node;
};

function condition(item, c, i, phase) {
  const conds = (next) => change((d) => ops.setItem(d, item.id, { wait: { ...item.wait, conds: next } }));
  const put = (patch) => conds(item.wait.conds.map((x, j) => (j === i ? { ...x, ...patch } : x)));
  const kind = ops.CONDITIONS[c.type].kind;
  const out = el("div", { className: "cond" }, select(Object.entries(ops.CONDITIONS).map(([v, x]) => [v, x.label]), c.type, (type) => put({ type, row: "" }), "Condition"));
  if (kind) out.append(rowSelect(kind, phase, c.row, (row) => put({ row })));
  if (c.type === "dead") out.append(" left: ", number(c.n ?? 0, "Members left", (n) => put({ n }), 99));
  if (c.type === "seconds") out.append(number(c.seconds ?? 10, "Seconds", (seconds) => put({ seconds })), " s");
  if (c.type === "boss") out.append(" below ", number(Math.round((c.fraction ?? 0.5) * 100), "Percent", (n) => put({ fraction: Math.min(100, n) / 100 }), 100), " %");
  out.append(button("x", () => conds(item.wait.conds.filter((_, j) => j !== i)), { ariaLabel: "Remove condition" }));
  return out;
}

// One change of an encounter block.
// Line numbers are those of the server's last answer, so a second change waits for it.
const editBlock = (e, lines) => (editor.mission.stale ? say("still saving the last change, one moment") : change((d) => ops.setBlock(d, e.unit, e.block, lines(e.lines))));

// The encounter script an item starts: its lines in order, with what each places.
function thread(key) {
  const e = editor.mission.encounters[key];
  const arrays = Object.entries(e.known).filter(([, x]) => x.array).map(([n]) => n);
  const what = (name) => e.known[name.replace(/\[.*$/, "")];
  // an entry like sq_x[0] is one group of a set, not the set
  const how = (name) => ({ array: what(name).array && !name.includes("["), verb: what(name).kind === "object" ? "create" : "place" });
  const groups = Object.keys(e.known).map((n) => [n, `${e.known[n].kind === "object" ? "object" : "group"} ${n}`]);
  const list = el("ol", { className: "thread" }, ...e.lines.map((text, i) => {
    const row = el("li", {}, el("code", { textContent: text.trim() }));
    if (!editor.editing || /^\s*(#|$)/.test(text)) return row;
    const bar = el("div", { className: "cond" });
    for (const name of e.places[i]) {
      const to = e.lines.map((l, j) => [String(j), `after: ${l.trim().slice(0, 60)}`]).filter(([j]) => Number(j) !== i && e.places[j].length);
      bar.append(el("span", { textContent: name }),
        button("x", () => editBlock(e, (lines) => ops.removePlacement(lines, i, name, e.places[i])), { ariaLabel: `Stop placing ${name}` }),
        select([["", "move to..."], ...to], "", (j) => j && editBlock(e, (lines) => ops.movePlacement(lines, i, name, Number(j), e.places, how(name), arrays)), `Move ${name}`));
    }
    bar.append(select([["", "+ place here..."], ...groups], "", (name) => name && editBlock(e, (lines) =>
      ops.addPlacement(lines, i, name, how(name), arrays, e.places[i])), `Place something at line ${i + 1}`));
    row.append(bar);
    return row;
  }));
  return el("details", { open: editor.open.has(key), ontoggle: (ev) => editor.open[ev.target.open ? "add" : "delete"](key) },
    el("summary", { textContent: `encounter ${e.unit}: ${e.block}${e.shared > 1 ? ` (run by ${e.shared} statements)` : ""}` }), list);
}

function itemRow(item, index, step, phase) {
  const head = el("div", { className: "what" }, el("span", { textContent: ops.describe(item) }));
  const node = el("li", {}, head);
  if (item.code !== undefined) node.append(el("details", {}, el("summary", { textContent: "script" }), el("pre", { textContent: item.code })));
  node.append(...(editor.mission.calls[item.id] ?? []).map(thread));
  if (editor.editing) {
    const set = (next) => change((d) => ops.setItem(d, item.id, next));
    if (item.do) {
      const kind = ops.VERBS[item.do.verb].kind;
      node.append(el("div", { className: "cond" },
        select(Object.entries(ops.VERBS).map(([v, x]) => [v, x.label]), item.do.verb, (verb) => set({ do: { verb, row: "" } }), "Action"),
        ...(kind ? [rowSelect(kind, phase, item.do.row, (row) => set({ do: { ...item.do, row } }))] : [])));
    } else if (item.wait) {
      node.append(select([["all", "all of these"], ["any", "any of these"]], item.wait.mode, (mode) => set({ wait: { ...item.wait, mode } }), "All or any"),
        ...item.wait.conds.map((c, i) => condition(item, c, i, phase)),
        button("+ condition", () => set({ wait: { ...item.wait, conds: [...item.wait.conds, { type: "reach", row: "" }] } })));
    }
    head.append(button("up", () => change((d) => ops.moveItem(d, item.id, -1)), { ariaLabel: "Move up" }),
      button("down", () => change((d) => ops.moveItem(d, item.id, 1)), { ariaLabel: "Move down" }),
      button("x", () => change((d) => ops.removeItem(d, item.id)), { ariaLabel: "Remove" }));
    const others = ops.allSteps(editor.mission.draft).filter((s) => s.phase === phase && s.step.id !== step.id);
    if (others.length) head.append(select([["", "move to step..."], ...others.map((s) => [s.step.id, s.step.title])], "", (to) => to && change((d) => ops.moveItemTo(d, item.id, to)), "Move to step"));
    if (index > 0) head.append(button("split here", () => change((d) => ops.split(d, step.id, index))));
  }
  for (const w of editor.mission.warnings.filter((x) => x.item === item.id)) node.append(el("div", { className: "warn", textContent: w.text }));
  return node;
}

// The picked row of the world: where it is, and what can not be done with it.
function rowInfo(row) {
  const known = app.map?.rows?.[row.key];
  const places = known?.places?.length ?? 0;
  const where = places ? `${places} place(s) of its own` : known?.box || known?.volume ? "a volume" : "no known place";
  return el("div", { className: "rowinfo" },
    el("b", { textContent: row.name }),
    el("div", { textContent: `${row.kind}, ${where}${row.declare?.reason ? `. Not usable in a step: ${row.declare.reason}` : ""}` }),
    button("Add to the step", () => dropRow(row.key), { disabled: !editor.editing }),
    button("Move", null, { disabled: true, title: "No script verb moves an object or a group: the game puts them at their own places." }));
}

export function renderInspector() {
  const box = $("inspect");
  const row = app.rows.find((r) => r.key === app.selected);
  const found = editor.mission && ops.allSteps(editor.mission.draft).find((s) => s.step.id === editor.step);
  box.replaceChildren(...(row ? [rowInfo(row)] : []));
  if (!found) return;
  const { step, phase } = found;
  const title = el("input", { value: step.title, ariaLabel: "Step title", disabled: !editor.editing });
  title.onchange = () => change((d) => ops.rename(d, step.id, title.value));
  box.append(el("h3", { textContent: `Step in ${phase}${editor.editing ? "" : " (read-only: take the mission apart to change it)"}` }), title);
  if (editor.editing) {
    box.append(el("div", { className: "bar" },
      button("Join with next", () => change((d) => ops.join(d, step.id))),
      button("Duplicate", () => change((d) => ops.duplicate(d, step.id))),
      button(step.off ? "Switch on" : "Switch off", () => change((d) => ops.toggle(d, step.id))),
      select([["", "+ new step..."], ["empty", "Empty"], ...Object.entries(ops.TEMPLATES).map(([v, t]) => [v, t.title])], "", (t) => t && addStep(step.id, t), "New step from template")));
  }
  for (const w of editor.mission.warnings.filter((x) => x.step === step.id && !x.item)) box.append(el("div", { className: "warn", textContent: w.text }));
  box.append(el("ol", { className: "items" }, ...step.items.map((item, i) => itemRow(item, i, step, phase))));
  if (editor.editing) {
    box.append(el("div", { className: "bar" },
      select([["", "+ action..."], ...Object.entries(ops.VERBS).map(([v, x]) => [v, x.label])], "", (verb) => verb && change((d) => ops.addItem(d, step.id, { do: { verb, row: "" } })), "Add action"),
      button("+ wait for", () => change((d) => ops.addItem(d, step.id, { wait: { mode: "all", conds: [{ type: "reach", row: "" }] } })))));
  }
  if (editor.check) {
    box.append(el("h3", { textContent: `Check of my change: ${editor.check.problems.length} new problem(s)` }),
      ...editor.check.problems.map((p) => el("div", { className: "warn", textContent: `${p.sure}: ${p.text}${p.file ? ` (${p.file.split("/").at(-1)}:${p.line})` : ""}` })),
      ...editor.check.skipped.map((s) => el("div", { textContent: s })));
  }
  const general = editor.mission.warnings.filter((w) => !w.step);
  if (general.length) box.append(el("h3", { textContent: "Warnings" }), ...general.map((w) => el("div", { className: "warn", textContent: w.text })));
}

// The running mission moved to `phase`: its step is picked and brought into view. False until the strip has it.
export function follow(phase) {
  const step = editor.mission?.draft.phases.find((p) => p.phase === phase)?.steps[0];
  if (!step) return false;
  editor.step = step.id;
  app.selected = null;
  render();
  document.querySelector(`#strip li[data-step="${step.id}"]`)?.scrollIntoView({ block: "nearest", inline: "center" });
  return true;
}

export function render() {
  renderStrip();
  renderInspector();
  $("draftname").textContent = editor.editing ? `draft ${editor.mission.draft.name}` : editor.mission ? "the world's own mission" : "";
  for (const id of ["undo", "redo", "playdraft", "export", "checkchange", "exportpatch"]) $(id).disabled = !editor.editing;
  $("undo").disabled ||= editor.past.length === 0;
  $("redo").disabled ||= editor.future.length === 0;
  $("takeapart").disabled = !editor.mission || editor.editing;
}
