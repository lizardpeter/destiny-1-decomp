// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Edits of a draft from the command line, with undo, and the draft's change as a patch against the world's scripts for
// whoever writes their generator. A draft changes what a mission's script does and in which order; no script can set
// where a group or an object stands, so there is nothing to move in space.

import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { allSteps, describe } from "../sandbox/draft_ops.js";
import { changedFiles, draftDir, linesOfBlock, loadDraft, placements, saveDraft, takeApart } from "./sandbox_mission.mjs";

const KEPT = 100; // edits that can be undone

const load = (data, name) => {
  if (!existsSync(join(draftDir(data, name), "draft.json"))) throw new Error(`no draft ${name}; take a mission apart first`);
  return loadDraft(data, name);
};
const historyPath = (data, name) => join(draftDir(data, name), "undo.json");
const history = (data, name) => (existsSync(historyPath(data, name)) ? JSON.parse(readFileSync(historyPath(data, name), "utf8")) : []);

// Saves `edit(draft)` and remembers the draft before it.
export function editDraft(data, name, edit) {
  const before = load(data, name);
  const after = edit(before);
  saveDraft(data, after);
  writeFileSync(historyPath(data, name), JSON.stringify([...history(data, name), { before, after }].slice(-KEPT)));
  return after;
}

// Takes the last editDraft back, unless the draft changed since (the page saves it too): that is not thrown away.
export function undoDraft(data, name) {
  const all = history(data, name);
  const last = all.pop();
  if (!last) throw new Error("nothing to undo");
  if (JSON.stringify(load(data, name)) !== JSON.stringify(last.after)) throw new Error("the draft was changed in the page since; undo it there");
  saveDraft(data, last.before);
  writeFileSync(historyPath(data, name), JSON.stringify(all));
  return last.before;
}

// The longest run of equal entries in both, as [index in a, index in b] pairs.
function common(a, b) {
  let head = 0;
  while (head < a.length && head < b.length && a[head] === b[head]) head++;
  let tail = 0;
  while (tail < a.length - head && tail < b.length - head && a[a.length - 1 - tail] === b[b.length - 1 - tail]) tail++;
  const n = a.length - head - tail;
  const m = b.length - head - tail;
  const len = Array.from({ length: n + 1 }, () => new Int32Array(m + 1));
  for (let i = n - 1; i >= 0; i--) {
    for (let j = m - 1; j >= 0; j--) len[i][j] = a[head + i] === b[head + j] ? len[i + 1][j + 1] + 1 : Math.max(len[i + 1][j], len[i][j + 1]);
  }
  const out = Array.from({ length: head }, (_, i) => [i, i]);
  for (let i = 0, j = 0; i < n && j < m;) {
    if (a[head + i] === b[head + j]) out.push([head + i++, head + j++]);
    else if (len[i + 1][j] >= len[i][j + 1]) i++;
    else j++;
  }
  for (let k = tail; k > 0; k--) out.push([a.length - k, b.length - k]);
  return out;
}

const linesOf = (text) => text.replace(/\r/g, "").replace(/\n$/, "").split("\n");

// A unified diff of one file, three lines around each change.
export function unified(path, oldText, newText) {
  const a = linesOf(oldText);
  const b = linesOf(newText);
  const ops = []; // [mark, line, index in a, index in b]
  let i = 0;
  let j = 0;
  for (const [x, y] of [...common(a, b), [a.length, b.length]]) {
    while (i < x) ops.push(["-", a[i], i++, j]);
    while (j < y) ops.push(["+", b[j], i, j++]);
    if (x < a.length) ops.push([" ", a[x], i++, j++]);
  }
  const hunks = [];
  ops.forEach(([mark], k) => {
    if (mark === " ") return;
    const last = hunks.at(-1);
    if (last && k - last[1] <= 6) last[1] = k;
    else hunks.push([k, k]);
  });
  if (!hunks.length) return "";
  const out = [`--- a/${path}`, `+++ b/${path}`];
  for (const [from, to] of hunks) {
    const part = ops.slice(Math.max(0, from - 3), to + 4);
    const oldCount = part.filter(([mark]) => mark !== "+").length;
    const newCount = part.filter(([mark]) => mark !== "-").length;
    const [, , atA, atB] = part[0];
    out.push(`@@ -${oldCount ? atA + 1 : atA},${oldCount} +${newCount ? atB + 1 : atB},${newCount} @@`, ...part.map(([mark, line]) => mark + line));
  }
  return `${out.join("\n")}\n`;
}

// What the draft does differently, in words, one line a phase and kind of change.
function summary(draft, info) {
  const original = takeApart(info, draft.name);
  const itemsOf = (p) => p?.steps.filter((s) => !s.off).flatMap((s) => s.items) ?? [];
  const out = [];
  for (const p of draft.phases) {
    const before = itemsOf(original.phases.find((x) => x.phase === p.phase));
    const after = itemsOf(p);
    const was = new Map(before.map((item) => [item.id, item]));
    const is = new Set(after.map((item) => item.id));
    const [a, b] = [before.filter((item) => is.has(item.id)), after.filter((item) => was.has(item.id))];
    const stayed = new Set(common(a.map((item) => item.id), b.map((item) => item.id)).map(([, y]) => b[y].id));
    const say = (word, items) => items.length && out.push(`${p.phase}: ${word} ${items.map(describe).join(" | ")}`);
    say("removed", before.filter((item) => !is.has(item.id)));
    say("added", after.filter((item) => !was.has(item.id)));
    say("changed", b.filter((item) => JSON.stringify(item) !== JSON.stringify(was.get(item.id))));
    say("moved", b.filter((item) => !stayed.has(item.id)));
  }
  for (const e of draft.encounters ?? []) {
    const unit = info.units.get(e.unit);
    const before = linesOfBlock(unit, e.block);
    if (before.join("\n") === e.lines.join("\n")) continue;
    const [was, is] = [before, e.lines].map((lines) => placements(unit, lines).flat());
    const less = (a, b) => {
      const left = [...b];
      return a.filter((x) => !(left.includes(x) && left.splice(left.indexOf(x), 1)));
    };
    const [removed, added] = [less(was, is), less(is, was)];
    const at = `${e.unit}.${e.block}`;
    if (removed.length) out.push(`${at}: no longer places ${removed.join(", ")}`);
    if (added.length) out.push(`${at}: now also places ${added.join(", ")}`);
    if (!removed.length && !added.length) out.push(`${at}: places the same in another order or call`);
  }
  const order = (d) => d.phases.filter((p) => p.steps.some((s) => !s.off)).map((p) => p.phase).join(", ");
  if (order(draft) !== order(original)) out.push(`phases are now: ${order(draft)}`);
  return out;
}

// The patch from the world's own scripts to the draft's; "" when nothing differs. The sandbox's own marks in the
// compiled scripts are left out. Paths are those of the repository.
export function patch(draft, worldDir) {
  const { info, files } = changedFiles(draft, worldDir);
  const diffs = files.map(({ path, text }) => {
    const own = text.split("\n").filter((l, i) => !(i === 0 && l === "# Changed in the mission sandbox.") && !/^\s*print\("draft-step s\d+"\)$/.test(l)).join("\n");
    return unified(`ps4/scripts/56578/${draft.world}/${path}`, info.files.find((f) => f.path === path).text, own);
  }).join("");
  if (!diffs) return "";
  const head = [`${draft.world}, draft ${draft.name}. Make the change in the mission's generator where it has one: a generated script edited by hand is overwritten.`, ...summary(draft, info)];
  return `${head.map((l) => `# ${l}`).join("\n")}\n${diffs}`;
}

// The problems of the changed scripts that the world's own do not have. Lines move with an edit and times differ from
// run to run, so neither tells two problems apart.
export function newProblems(before, after) {
  const id = (p) => [p.kind, p.key, p.step, p.text?.replace(/\b\d+(?:\.\d+)? (s|m)\b/g, "# $1")].join("|");
  const left = before.map(id);
  return after.filter((p) => {
    const at = left.indexOf(id(p));
    if (at >= 0) left.splice(at, 1);
    return at < 0;
  });
}

// One line a step and item, with the ids the other commands take.
export const outline = (draft) => allSteps(draft).flatMap(({ step, phase }) => [`${step.id}  ${phase}  ${step.title}${step.off ? " (off)" : ""}`,
  ...step.items.map((item) => `  ${item.id}  ${describe(item)}`)]);
