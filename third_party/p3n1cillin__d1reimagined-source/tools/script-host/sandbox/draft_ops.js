// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// What a mission draft is and what can be done to it, used by the page and by the server (src/sandbox_mission.mjs).
// A draft:
//   { v: 1, name, world, title, phases: [ { phase, steps: [ { id, title, off, items: [ item ] } ] } ] }
// A phase is one of the world's own: the game knows a phase by its name, and the rows a phase's script declares are
// that phase's, so a draft cannot invent one. A step is a stretch of the phase's main script. An item is one of
//   { id, code }                                              statements of the original, word for word
//   { id, do: { verb, row } }                                 one action
//   { id, wait: { mode: "all"|"any", conds: [ cond ] } }      cond: { type, row?, n?, seconds?, fraction? }
// where `row` is a member name. Every operation returns a new draft and leaves the one given alone.

export const VERBS = {
  place: { label: "Place enemy group", kind: "squad" },
  remove: { label: "Remove enemy group", kind: "squad" },
  goal: { label: "Show goal", kind: "objective" },
  goal_done: { label: "Complete goal", kind: "objective" },
  line: { label: "Play line or music", kind: "sequence" },
  film: { label: "Play film", kind: "film" },
  open: { label: "Open door", kind: "object" },
  close: { label: "Close door", kind: "object" },
  create: { label: "Put object in the world", kind: "object" },
  delete: { label: "Take object away", kind: "object" },
  complete: { label: "End the mission with its reward", kind: null },
};

export const CONDITIONS = {
  reach: { label: "Place reached", kind: "trigger" },
  dead: { label: "Group dead (or n left)", kind: "squad" },
  use: { label: "Console used or scan done", kind: "object" },
  line: { label: "Line finished", kind: "sequence" },
  film: { label: "Film finished", kind: "film" },
  seconds: { label: "Seconds passed", kind: null },
  boss: { label: "Boss health below", kind: "member" },
};

const one = (type, more) => ({ wait: { mode: "all", conds: [{ type, ...more }] } });

export const TEMPLATES = {
  reach: { title: "Reach a place", items: [one("reach", { row: "" })] },
  kill: { title: "Kill a group", items: [{ do: { verb: "place", row: "" } }, one("dead", { row: "", n: 0 })] },
  hold: { title: "Hold a place", items: [one("reach", { row: "" }), { do: { verb: "place", row: "" } }, one("seconds", { seconds: 60 })] },
  scan: { title: "Scan with the Ghost", items: [one("use", { row: "" })] },
  console: { title: "Use a console", items: [one("use", { row: "" }), { do: { verb: "open", row: "" } }] },
  boss: { title: "Boss", items: [{ do: { verb: "place", row: "" } }, one("dead", { row: "", n: 0 })] },
  talk: { title: "Talk", items: [{ do: { verb: "line", row: "" } }, one("line", { row: "" })] },
  film: { title: "Film", items: [{ do: { verb: "film", row: "" } }, one("film", { row: "" })] },
  end: { title: "End with reward", items: [{ do: { verb: "complete" } }] },
};

// A condition of the scripts in words, for the shapes the mission scripts use most.
export function plain(on) {
  return on.split(/ or /).map((part) => part
    .replace(/^(\w+)\.(entered|passed)\(\)$/, "the party to reach $1")
    .replace(/^(.*)\.reached\(\)$/, "the party to arrive ($1)")
    .replace(/^(.*)\.(?:cleared|\w+_cleared)\(\)$/, "the fight to be cleared ($1)")
    .replace(/^(.*)\.is_triggered\(\)$/, "somebody to walk into $1")
    .replace(/^not (.*)\.is_alive\(\)$/, "$1 to fall")
    .replace(/^squad_gone\((.*)\)$/, "squad $1 to be gone")
    .replace(/^squads_dead\((.*)\)$/, "these squads to die: $1")
    .replace(/^(.*)\.alive_count\(\) (?:==|<=) (\d+)$/, "$1 down to $2 alive")
    .replace(/^(.*)\.is_done\(\)$/, "$1 to finish")).join(", or ");
}

const STATEMENTS = [
  [/^sleep_until_timeout\((.*), (\d+)\).*$/, (m, on, s) => `Wait up to ${s} s for ${plain(on)}`],
  [/^sleep_until\((.*)\)\s*(#.*)?$/, (m, on) => `Wait for ${plain(on)}`],
  [/^sleep\((.*)\)$/, "Wait $1 seconds"],
  [/^(\w+)\.announce\(\)$/, "Show goal $1"],
  [/^(\w+)\.finish\(\)$/, "Complete goal $1"],
  [/^(\w+)\.reset\(\)$/, "Arm trigger $1"],
  [/^(\w+)\.place\(\)$/, "Place enemy group $1"],
  [/^(\w+)\.start\(\)$/, "Play $1"],
  [/^set_activity_complete\(\)$/, "End the mission with its reward"],
  [/^(enc_\w+|bundle_\w+)\.(\w+)\((.*)\)$/, "$1: $2($3)"],
];

// What an item says, in one line.
export function describe(item) {
  if (item.do) return `${VERBS[item.do.verb]?.label ?? item.do.verb}${item.do.verb === "complete" ? "" : `: ${item.do.row || "(pick one)"}`}`;
  if (item.wait) {
    return `Wait for ${item.wait.conds.map((c) => {
      if (c.type === "seconds") return `${c.seconds} seconds`;
      const what = c.row || "(pick one)";
      if (c.type === "dead") return c.n ? `${what} down to ${c.n}` : `${what} dead`;
      if (c.type === "boss") return `${what} below ${Math.round((c.fraction ?? 0.5) * 100)} % health`;
      return `${CONDITIONS[c.type]?.label.toLowerCase() ?? c.type}: ${what}`;
    }).join(item.wait.mode === "any" ? " or " : " and ")}`;
  }
  return item.code.split("\n").map((l) => l.trim()).filter((l) => l && !l.startsWith("#"))
    .map((l) => STATEMENTS.reduce((text, [find, say]) => (text === l && find.test(l) ? l.replace(find, say) : text), l))
    .slice(0, 3).join("; ");
}

// ---- Operations ----------------------------------------------------------------------------------------------

export const clone = (value) => JSON.parse(JSON.stringify(value));

export const allSteps = (draft) => draft.phases.flatMap((p, pi) => p.steps.map((step, si) => ({ step, phase: p.phase, pi, si })));

function newId(draft, prefix) {
  let top = 0;
  for (const { step } of allSteps(draft)) {
    for (const id of [step.id, ...step.items.map((i) => i.id)]) top = Math.max(top, Number(String(id).slice(1)) || 0);
  }
  return `${prefix}${top + 1}`;
}

const locate = (draft, id) => {
  const at = allSteps(draft).find((s) => s.step.id === id);
  if (!at) throw new Error(`no step ${id}`);
  return at;
};

function change(draft, edit) {
  const next = clone(draft);
  edit(next);
  return next;
}

// The step ends before item `index`; the rest becomes the next step of the same phase.
export const split = (draft, id, index) => change(draft, (d) => {
  const { step, pi, si } = locate(d, id);
  if (!(index > 0 && index < step.items.length)) throw new Error("split between two items");
  const rest = step.items.splice(index);
  d.phases[pi].steps.splice(si + 1, 0, { id: newId(d, "s"), title: `${step.title} (2)`, off: step.off, items: rest });
});

// With the next step of the same phase (a phase's rows are its own, so never across phases).
export const join = (draft, id) => change(draft, (d) => {
  const { step, pi, si } = locate(d, id);
  const next = d.phases[pi].steps[si + 1];
  if (!next) throw new Error("this is the last step of its phase, and phases cannot be joined");
  step.items.push(...next.items);
  d.phases[pi].steps.splice(si + 1, 1);
});

export const duplicate = (draft, id) => change(draft, (d) => {
  const { step, pi, si } = locate(d, id);
  const copy = { ...clone(step), id: newId(d, "s"), title: `${step.title} (copy)` };
  d.phases[pi].steps.splice(si + 1, 0, copy);
  let n = Number(newId(d, "i").slice(1));
  for (const item of copy.items) item.id = `i${n++}`;
});

export const toggle = (draft, id) => change(draft, (d) => {
  const { step } = locate(d, id);
  step.off = !step.off;
});

// Step `id` goes before step `before` (of the same phase), or to the end of its phase when `before` is null.
export const moveStep = (draft, id, before) => change(draft, (d) => {
  const from = locate(d, id);
  const to = before === null ? null : locate(d, before);
  if (to && to.pi !== from.pi) throw new Error("a step stays in its phase: its triggers and goals are that phase's rows. Move the whole phase instead.");
  if (before === id) return;
  const steps = d.phases[from.pi].steps;
  const [moved] = steps.splice(from.si, 1);
  steps.splice(to ? steps.findIndex((s) => s.id === before) : steps.length, 0, moved);
});

export const movePhase = (draft, phase, by) => change(draft, (d) => {
  const at = d.phases.findIndex((p) => p.phase === phase);
  const to = at + by;
  if (at < 0 || to < 0 || to >= d.phases.length) throw new Error("no phase there");
  const [moved] = d.phases.splice(at, 1);
  d.phases.splice(to, 0, moved);
});

// A new step after step `after`, empty or from a template.
export const addStep = (draft, after, template) => change(draft, (d) => {
  const { pi, si } = locate(d, after);
  const t = TEMPLATES[template] ?? { title: "New step", items: [] };
  const step = { id: newId(d, "s"), title: t.title, off: false, items: [] };
  d.phases[pi].steps.splice(si + 1, 0, step);
  for (const item of t.items) step.items.push({ id: newId(d, "i"), ...clone(item) });
});

export const addItem = (draft, id, item, index) => change(draft, (d) => {
  const { step } = locate(d, id);
  step.items.splice(index ?? step.items.length, 0, { ...clone(item), id: newId(d, "i") });
});

const itemAt = (draft, id) => {
  for (const { step } of allSteps(draft)) {
    const i = step.items.findIndex((x) => x.id === id);
    if (i >= 0) return [step.items, i];
  }
  throw new Error(`no item ${id}`);
};

export const setItem = (draft, id, item) => change(draft, (d) => {
  const [items, i] = itemAt(d, id);
  items[i] = { ...clone(item), id };
});

export const removeItem = (draft, id) => change(draft, (d) => {
  const [items, i] = itemAt(d, id);
  items.splice(i, 1);
});

export const moveItem = (draft, id, by) => change(draft, (d) => {
  const [items, i] = itemAt(d, id);
  if (i + by < 0 || i + by >= items.length) return;
  const [moved] = items.splice(i, 1);
  items.splice(i + by, 0, moved);
});

// Item `id` to step `to` of the same phase, before its item `index` (at the end without one).
export const moveItemTo = (draft, id, to, index) => change(draft, (d) => {
  const [items, i] = itemAt(d, id);
  const target = locate(d, to);
  if (!d.phases[target.pi].steps.some((s) => s.items === items)) throw new Error("an item stays in its phase: what it names is that phase's");
  const [moved] = items.splice(i, 1);
  target.step.items.splice(index ?? target.step.items.length, 0, moved);
});

// ---- Placements in an encounter script ---------------------------------------------------------------------------
// draft.encounters holds the body lines of the encounter blocks that were changed: [{ unit, block, lines }].

export const setBlock = (draft, unit, block, lines) => change(draft, (d) => {
  d.encounters = [...(d.encounters ?? []).filter((e) => e.unit !== unit || e.block !== block), { unit, block, lines }];
});

const indentOf = (line) => /^\s*/.exec(line)[0];
const LIST = /(?<![\w\])])\[((?:[^[\]]|\[[^[\]]*\])*)\]/g; // a list (not an index), whose entries may be indexed
const entries = (inner) => inner.split(",").map((x) => x.trim()).filter(Boolean);

// `placed` is what line `i` places (sandbox_mission's placements). `name` no longer placed by that line: taken out of its
// list, or the line goes.
export function removePlacement(lines, i, name, placed = []) {
  const out = [...lines];
  let listed = false;
  const without = out[i].replace(LIST, (whole, inner) => {
    const all = entries(inner);
    const at = listed ? -1 : all.indexOf(name);
    if (at < 0) return whole;
    listed = true;
    all.splice(at, 1);
    return `[${all.join(", ")}]`;
  });
  if (listed) out[i] = without;
  else {
    const others = placed.filter((x) => x !== name);
    if (others.length) throw new Error(`this line also places ${others.join(", ")}, so ${name} cannot be taken out on its own`);
    // a block must keep a statement
    const prev = out.slice(0, i).findLast((l) => l.trim() && !l.trim().startsWith("#"));
    const next = out.slice(i + 1).find((l) => l.trim() && !l.trim().startsWith("#"));
    const width = indentOf(out[i]).length;
    const alone = (!prev || indentOf(prev).length < width) && (!next || indentOf(next).length < width);
    out.splice(i, 1, ...(alone ? [`${indentOf(out[i])}pass`] : []));
  }
  return out;
}

// `name` placed where line `i` is: into the list of the same sort (single groups, or arrays of them) when that line places
// from a list, else as a line of its own after it.
export function addPlacement(lines, i, name, { array = false, verb = "place" } = {}, arrays = [], placed = []) {
  const out = [...lines];
  const lists = verb === "place" && placed.length ? [...out[i].matchAll(LIST)] : [];
  const sort = (x) => arrays.includes(x);
  const target = lists.find((m) => entries(m[1]).length && sort(entries(m[1])[0]) === array) ?? (lists[array ? 1 : 0] && !entries(lists[array ? 1 : 0][1]).length ? lists[array ? 1 : 0] : undefined);
  if (target) {
    const to = `[${[...entries(target[1]), name].join(", ")}]`;
    out[i] = out[i].slice(0, target.index) + to + out[i].slice(target.index + target[0].length);
    return out;
  }
  if (array) throw new Error("a set of groups is added to a call that already places sets");
  // after the whole statement line `i` is part of: brackets may hold it open over several lines
  let depth = 0;
  let start = 0;
  let end = 0;
  for (; end < out.length; end++) {
    if (depth <= 0 && end <= i) start = end;
    const code = out[end].replace(/"[^"]*"|'[^']*'/g, "").replace(/#.*$/, "");
    depth += (code.match(/[([{]/g)?.length ?? 0) - (code.match(/[)\]}]/g)?.length ?? 0);
    if (end >= i && depth <= 0) break;
  }
  out.splice(end + 1, 0, `${indentOf(out[start])}${/:\s*(#.*)?$/.test(out[end]) ? "    " : ""}${name}.${verb}()`);
  return out;
}

// From line `i` to line `j`; `places` is what each line places.
export function movePlacement(lines, i, name, j, places, how, arrays) {
  const without = removePlacement(lines, i, name, places[i]);
  // taking a whole line out moves the ones below it up
  return addPlacement(without, j - (j > i ? lines.length - without.length : 0), name, how, arrays, places[j]);
}

export const rename = (draft, id, title) => change(draft, (d) => {
  locate(d, id).step.title = String(title).slice(0, 60);
});
