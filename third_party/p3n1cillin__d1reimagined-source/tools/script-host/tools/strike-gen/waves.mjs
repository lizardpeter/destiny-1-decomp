// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A group arrives when the original sent it, not always "after everything before it is down". waves.tsv holds, for pairs of groups our scripts
// held apart, how the later one came in recordings of the original: with the earlier one (together), when few of it were left (few_left), after a
// time with it still standing (time) or at a place (trigger, never followed). applyWaves() does one thing to a followed pair: it places the later
// group in front of the full kill wait between the two, or of several in a row on the earlier group's squads alone (behind a new few-left or
// time limit on them where the row says so). No wait is removed or weakened,
// and a placement never crosses a trigger, door, objective, flag, dialogue or area wait. A row whose `left` column names a reason is not followed; `most` is how many squads a followed row's block may have standing
// at once. Whether a row is already applied
// is read from the script itself. A "together" row's `seconds` is the spacing of the two in the recording: a sleep in front of the later squad. Ours: the 2 that are "few". Each generator calls applyWaves() after writing; running it again changes nothing (hand-written worlds too).
// test/waves_as_recorded.test.mjs walks every row.

import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { splitTop } from "./carry.mjs";

export const FEW = 2; // squads' members left (ours, from the recordings' "few")
const SCRIPTS = fileURLToPath(new URL("../../../../ps4/scripts/56578", import.meta.url));
const DATA = fileURLToPath(new URL("waves.tsv", import.meta.url));
const ORDER = ["together", "time", "few_left", "trigger"];
const RECORDED = "read from recordings of the original";
// a recording that has the two arrive one after the other: the sleep between them (not a step), with a way out past the wave window of 3 s
const SPACING = "the spacing of one recording";
const WINDOW = 3;

export function rows(file = DATA) {
  return readFileSync(file, "utf8").split(/\r?\n/).filter((l) => l && !l.startsWith("#")).slice(1).map((l) => {
    const [world, script, later, earlier, how, seconds, left, most] = l.split("\t");
    return { world, script, later, earlier: earlier.split("+"), how, seconds: Number(seconds) || 0, left: left ?? "", most: Number(most) || 0 };
  });
}

// ---- reading one script ---------------------------------------------------------------------------------------------------------------
const arraysOf = (text) => new Map([...text.matchAll(/^static_array<squad, (\d+)> (\w+)/gm)].map((m) => [m[2], Number(m[1])]));

// "[a, b[0]], [arr]" -> element refs, or null when an argument is not a list
function refs(args, arrays) {
  const out = [];
  for (const a of splitTop(args)) {
    if (!a.startsWith("[") || !a.endsWith("]")) return null;
    for (const n of splitTop(a.slice(1, -1))) {
      if (arrays.has(n)) for (let i = 0; i < arrays.get(n); i++) out.push(`${n}[${i}]`);
      else out.push(n);
    }
  }
  return out;
}

const UNIT = /^(?:carry_mark|arm_squad|order_squad)\(([\w[\]]+)\)$|^([\w[\]]+?)(?:__\w+)?\.(?:place|set_task|set_objective)\(.*\)$/;
// lines a placement may pass: they wait for nothing
const NOTE = /^(?:\w+(?:\.\w+)?\.reset\(\)|print\(.*\))$/;
const TRIGGER = /^sleep_until(?:_timeout)?\((?:[\w.]+\.(?:is_triggered|test_any_inside|test_all_inside|was_entered|entered|arrived)\(\)(?: or )?)+(?:, [\d.]+)?\)$/;

// One top-level statement (its comment lines before it, its own line and what is indented under it) -> items
function classify(lines, arrays) {
  const at = lines.findIndex((l) => !/^\s*#/.test(l) && l.trim());
  if (at < 0) return [{ kind: "note", squads: [], lines }];
  const code = lines[at].replace(/\s+#.*$/, "").trim();
  const item = (kind, squads = [], more = {}) => ({ kind, squads, lines, ...more });
  let m = /^(fight|place_group|place_squads|place_arrays)\((.*)\)$/.exec(code);
  if (m) {
    const squads = refs(m[2], arrays);
    if (!squads) return [item("barrier")];
    if (m[1] !== "fight") return [item("place", squads)];
    const pair = { lines };
    return [item("place", squads, { pair }), item("wait", squads, { pair })];
  }
  const loop = /^for (\w+) in (\w+):$/.exec(code);
  if (loop && arrays.has(loop[2]) && lines.slice(at + 1).every((l) => UNIT.exec(l.replace(/\s+#.*$/, "").trim())?.slice(1).find(Boolean) === loop[1])) {
    return [item("place", Array.from({ length: arrays.get(loop[2]) }, (_, i) => `${loop[2]}[${i}]`), { unit: loop[2] })];
  }
  const unit = UNIT.exec(code);
  if (unit) return [item("place", [unit[1] ?? unit[2]], { unit: unit[1] ?? unit[2] })];
  const gap = lines[at].includes(SPACING) && /^sleep(?:\(|_until_timeout\(.*, )([\d.]+)\)$/.exec(code);
  if (gap) return [item("note", [], { gap: Number(gap[1]) })];
  const dead = /(?:squads_dead|group_dead|arrays_dead)\(((?:[^()]|\([^()]*\))*)\)/g;
  m = /^sleep_until(_timeout)?\((.*)\)$/.exec(code);
  if (m) {
    const [body, limit] = m[1] ? splitTop(m[2]) : [m[2]];
    const low = /^squads_low\((.*), \d+\)$/.exec(body);
    if (low) return [item("eased", refs(low[1], arrays) ?? [], { how: "few_left" })];
    const calls = [...body.matchAll(dead)];
    if (calls.length && !body.replace(dead, "").replace(/\band\b/g, "").trim()) {
      const squads = calls.map((c) => refs(c[1], arrays));
      // a time limit of our own is the marked one; any other limit on a wait is a step like the rest
      if (squads.every(Boolean)) {
        if (limit === undefined) return [item("wait", squads.flat())];
        if (lines[at].includes(RECORDED)) return [item("eased", squads.flat(), { how: "time", seconds: Number(limit) })];
      }
    }
  }
  return [item(TRIGGER.test(code) ? "trigger" : NOTE.test(code) ? "note" : "barrier")];
}

// text -> [{ head: [lines] } | { head, items }]: the bodies of the top-level defs and scripts as items
export function parse(text) {
  const arrays = arraysOf(text);
  const blocks = [];
  let cur = { head: [], body: [], def: false };
  for (const l of text.split("\n")) {
    const header = /^(def|script|command_script)\s/.test(l);
    if (cur.def && !header && (!l.trim() || /^\s/.test(l))) cur.body.push(l);
    else if (header || cur.def) {
      blocks.push(cur);
      cur = { head: [l], body: [], def: header };
    } else cur.head.push(l);
  }
  blocks.push(cur);
  for (const b of blocks) {
    const items = [];
    let stmt = [];
    let tail = [];
    const flush = () => {
      if (stmt.length) items.push(...classify(stmt, arrays));
      stmt = [];
    };
    for (const l of b.body) {
      if (!l.trim()) { tail.push(l); continue; }
      if (/^ {4}\S/.test(l) && stmt.some((x) => !/^\s*#/.test(x))) flush();
      stmt.push(...tail, l);
      tail = [];
    }
    flush();
    // the lines of one squad's placement are one item
    const joined = [];
    for (const it of items) {
      const prev = joined.at(-1);
      if (it.unit && prev?.unit === it.unit) prev.lines = [...prev.lines, ...it.lines];
      else joined.push(it);
    }
    b.items = joined;
    b.tail = tail;
  }
  return { blocks, arrays };
}

// ---- writing it back ------------------------------------------------------------------------------------------------------------------
// "[singles]", "[whole arrays]"; with `split` false every element stays a single (a script whose helpers take one list)
function lists(squads, arrays, split = true) {
  const left = new Set(squads);
  const whole = [];
  for (const [name, n] of split ? arrays : []) {
    const all = Array.from({ length: n }, (_, i) => `${name}[${i}]`);
    if (all.every((x) => left.has(x))) {
      whole.push(name);
      all.forEach((x) => left.delete(x));
    }
  }
  return [`[${[...left].join(", ")}]`, `[${whole.join(", ")}]`];
}

export function emit(parsed, text) {
  const { blocks, arrays } = parsed;
  const oneArg = /^def fight\(squads\):/m.test(text);
  const call = (fn, squads) => {
    const [a, g] = lists(squads, arrays);
    return g === "[]" ? `${fn}(${a}${oneArg ? "" : ", []"})` : `${fn}(${a}, ${g})`;
  };
  const place = (squads) => {
    const [a, g] = lists(squads, arrays, /^def place_squads\(/m.test(text));
    return g === "[]" ? `place_group(${a})` : `place_squads(${a}, ${g})`;
  };
  const dead = (squads) => {
    const [a, g] = lists(squads, arrays, /^def squads_dead\(/m.test(text));
    if (g === "[]" && /^def group_dead\(/m.test(text)) return `group_dead(${a})`;
    return `squads_dead(${a}, ${g})`;
  };
  const out = [];
  for (const b of blocks) {
    out.push(...b.head);
    const items = b.items;
    for (let i = 0; i < items.length; i++) {
      const it = items[i];
      const next = items[i + 1];
      const comments = (it.lines ?? []).filter((l) => /^\s*#/.test(l));
      if (it.pair && next?.pair === it.pair && !it.changed && !next.changed) { out.push(...it.lines); i++; continue; }
      if (it.lines && !it.changed && !it.pair) { out.push(...it.lines); continue; }
      out.push(...comments);
      if (it.kind === "place" && next?.kind === "wait" && /^def fight\(/m.test(text) && it.squads.join() === next.squads.join()) {
        out.push(...(next.lines ?? []).filter((l) => /^\s*#/.test(l) && !comments.includes(l)), `    ${call("fight", it.squads)}`);
        i++;
      } else if (it.kind === "place") out.push(`    ${place(it.squads)}`);
      else if (it.gap) out.push(`    ${it.gap > WINDOW ? `sleep_until_timeout(${dead(it.earlier)}, ${it.gap})` : `sleep(${it.gap})`}  # ${RECORDED}: ${SPACING}`);
      else if (it.kind === "wait") out.push(`    sleep_until(${dead(it.squads)})`);
      else if (it.how === "few_left") {
        const [a, g] = lists(it.squads, arrays);
        out.push(`    sleep_until(squads_low(${a}, ${g}, ${FEW}))`);
      } else out.push(`    sleep_until_timeout(${dead(it.squads)}, ${it.seconds})  # ${RECORDED}, one observation`);
    }
    out.push(...(b.tail ?? []));
  }
  return out.join("\n");
}

const lowHelper = `# Ours: the next group comes when ${FEW} or fewer of this one are left (see tools/strike-gen/waves.mjs). A squad counts once reported.
def squads_low(squads, groups, n):
    ok = true
    left = 0
    for sq in squads:
        if not squad_gone(sq):
            if not sq.was_reported_alive():
                ok = false
            left = left + sq.alive_count()
    for group in groups:
        for sq in group:
            if not squad_gone(sq):
                if not sq.was_reported_alive():
                    ok = false
                left = left + sq.alive_count()
    return ok and left <= n

`;
// before the first def or script (and its annotations)
const addLow = (text) => (/^def squads_low\(/m.test(text) ? text : text.replace(/^(?:@\w+\(\)\n)*(?:def|script) /m, (m) => `${lowHelper}${m}`));

// ---- the rule -------------------------------------------------------------------------------------------------------------------------
export const flags = (text) => ({
  boss: (ref) => /(^|_)(mini|m)?(boss|ultra)(_squad)?\d*(\[\d+\])?$/i.test(ref) || text.includes(`gone(${ref}, "${ref}", true,`),
  kit: /^def squad_gone\(/m.test(text),
});
const placements = (items, squad) => items.flatMap((it, i) => (it.kind === "place" && it.squads.includes(squad) ? [i] : []));

// Where one row stands in the items of the block that places its later squad: { done } when nothing but placements lies between the earlier
// group's last placement and it (or it already stands behind the row's limit), { w, p, last, waited } when the full kill wait on the earlier group
// does (or several in a row, each on squads of that group alone), else { why }.
export function locate(items, row) {
  const later = placements(items, row.later);
  if (later.length !== 1) return { why: "placed more than once" };
  const [p] = later;
  const at = row.earlier.map((s) => placements(items, s));
  if (at.some((a) => !a.length)) return { why: "the earlier group is waited on elsewhere" };
  if (at.some((a) => a.length > 1)) return { why: "placed more than once" };
  const members = new Set(row.earlier);
  const has = (it) => it.squads.some((s) => members.has(s));
  const first = Math.min(...at.map((a) => a[0]));
  const last = Math.max(...at.map((a) => a[0]));
  if (last > p || (last === p && first !== p) || items.slice(first, last).some((it) => it.kind === "wait" && has(it))) return { why: "the earlier group is not placed at once" };
  const steps = items.slice(last + 1, p).map((it, i) => ({ it, i: last + 1 + i })).filter(({ it }) => it.kind !== "place" && it.kind !== "note");
  // the full waits after the placement have to name the whole earlier group
  const whole = (list) => row.earlier.every((s) => list.some((it) => it.kind === "wait" && it.squads.includes(s)));
  // already there: nothing but placements and the row's own limit on the earlier group in between
  const limits = steps.filter(({ it }) => it.kind === "eased" && it.how === row.how && row.earlier.every((s) => it.squads.includes(s)));
  const done = () => {
    if (!whole(items.slice(p + 1))) return { why: "no full wait on the whole earlier group" };
    const own = row.how === "together" ? !steps.length : row.how === "few_left" ? limits.length === 1 : limits.reduce((n, { it }) => n + it.seconds, 0) === row.seconds;
    return own ? { done: true } : { why: "our script already places it with the earlier group" };
  };
  if (!steps.length) return done();
  if (steps.some(({ it }) => it.kind === "trigger")) return { why: "a trigger stands between" };
  if (row.how === "trigger") return { why: "our script has no trigger between them" };
  const waits = steps.filter(({ it }) => it.kind === "wait");
  if (waits.length === 0 && steps.every(({ it }) => it.kind === "eased")) return done();
  const from = steps.indexOf(waits[0]);
  const tail = steps.slice(from);
  const several = tail.length > 1;
  if (!waits.length || !has(waits[0].it) || tail.some(({ it }) => it.kind !== "wait" || (several && !it.squads.every((s) => members.has(s))))) return { why: "a step between the two groups" };
  if (from > 0 && (row.how === "together" || !steps.slice(0, from).every(({ it }) => it.kind === "eased"))) return { why: "a step between the two groups" };
  if (!whole(items.slice(waits[0].i))) return { why: "no full wait on the whole earlier group" };
  return { w: waits[0].i, p, last, waited: tail.flatMap(({ it }) => it.squads) };
}

// Places the squads `moved` (all placed by the item at p) in front of the kill wait at w. Returns the new items, or a reason.
function move(items, { w, p, last, waited: killed }, moved, how, seconds, { boss, kit }) {
  const W = items[w];
  const P = items[p];
  const F = new Set(moved);
  if (moved.some(boss) || (how !== "together" && killed.some(boss))) return { why: "a boss or the last fight" };
  if (moved.some((s) => killed.includes(s))) return { why: "its own wait stands between" };
  if (P.unit && P.squads.length !== moved.length) return { why: "part of an array placed by one loop" };
  if (how === "few_left" && !kit) return { why: "no wait instance to count what is left" };
  const insert = [];
  if (how !== "together") {
    const limits = items.slice(last + 1, w).filter((it) => it.kind === "eased");
    if (limits.some((it) => it.how !== how || it.squads.join() !== killed.join())) return { why: "the group's wait already has another limit" };
    // a second group by time counts from what the block already waited on the same earlier group
    const waited = limits.reduce((n, it) => n + (it.seconds ?? 0), 0);
    if (how === "few_left" ? !limits.length : seconds > waited) insert.push({ kind: "eased", how, ...(how === "time" ? { seconds: seconds - waited } : {}), squads: killed, changed: true });
  }
  // one squad's own lines (or a loop's) move as they are: they give it its task
  insert.push(P.unit ? P : { kind: "place", squads: moved, changed: true });
  const out = [...items];
  const rest = P.squads.filter((s) => !F.has(s));
  if (rest.length) out[p] = { ...P, squads: rest, changed: true };
  // a fight() that is taken apart is written from its items, its comment once
  if (W.pair) out[w] = { ...W, lines: [] };
  if (rest.length && P.pair && out[p + 1]?.pair === P.pair) out[p + 1] = { ...out[p + 1], lines: [] };
  if (!rest.length) out.splice(p, 1);
  out.splice(w, 0, ...insert);
  return { items: out };
}

// The rows of one block applied to its items: { items, why: Map row -> "" or why it does not hold, changed, low }.
export function applyItems(items, list, script) {
  const why = new Map();
  const todo = new Set(list);
  let changed = false;
  let low = false;
  while (todo.size) {
    const at = [];
    // a row that does not hold yet may hold once another row's group has moved
    for (const r of todo) {
      const where = locate(items, r);
      why.set(r, where.why ?? "");
      if (where.done) todo.delete(r);
      else if (!where.why) at.push({ r, ...where });
    }
    if (!at.length) break;
    at.sort((a, b) => a.w - b.w || ORDER.indexOf(a.r.how) - ORDER.indexOf(b.r.how) || a.r.seconds - b.r.seconds || a.p - b.p);
    const first = at[0];
    const key = (a) => [a.w, a.p, a.r.how, a.r.seconds, a.r.earlier.join()].join(" ");
    const batch = at.filter((a) => key(a) === key(first));
    const moved = [...new Set(batch.map((a) => a.r.later))];
    const done = move(items, first, moved, first.r.how, first.r.seconds, script);
    for (const a of batch) {
      why.set(a.r, done.why ?? "");
      todo.delete(a.r);
    }
    if (done.items) {
      items = done.items;
      changed = true;
      low ||= first.r.how === "few_left";
    }
  }
  const spaced = space(items, list.filter((r) => r.how === "together" && r.seconds && !why.get(r)));
  if (spaced) {
    items = spaced;
    changed = true;
  }
  return { items, why, changed, low };
}

// seconds of spacing between the last placement of `squads` in front of the item at p, and it
export function spacing(items, squads, p) {
  let n = 0;
  for (let i = p - 1; i >= 0 && !(items[i].kind === "place" && items[i].squads.some((s) => squads.includes(s))); i--) n += items[i].gap ?? 0;
  return n;
}

// Puts the recorded spacing in front of the later squads of "together" rows, a placement's squads in the order they are due. Returns the new
// items, or null when every one stands.
function space(items, list) {
  const out = [...items];
  let changed = false;
  for (let p = 0; p < out.length; p++) {
    const P = out[p];
    if (P.kind !== "place") continue;
    const own = (s) => list.find((r) => r.later === s);
    // seconds still to wait before a squad of P
    const due = (s) => {
      const r = own(s);
      if (!r) return 0;
      const here = r.earlier.filter((e) => e !== s && P.squads.includes(e));
      return here.length ? r.seconds + Math.max(...here.map(due)) : Math.max(0, r.seconds - spacing(out, r.earlier, p));
    };
    const at = P.squads.map(due);
    if (P.unit) at.fill(Math.max(...at));
    if (!at.some(Boolean)) continue;
    const parts = [];
    let from = 0;
    for (const v of [...new Set(at)].sort((a, b) => a - b)) {
      const squads = P.squads.filter((s, i) => at[i] === v);
      if (v) parts.push({ kind: "note", gap: v - from, earlier: own(P.squads[at.indexOf(v)])?.earlier ?? list.find((r) => squads.includes(r.later)).earlier, squads: [], changed: true });
      parts.push(squads.length === P.squads.length ? P : { kind: "place", squads, changed: true });
      from = v;
    }
    // a fight() taken apart keeps its comment once
    if (parts[0] !== P && P.pair && out[p + 1]?.pair === P.pair) out[p + 1] = { ...out[p + 1], lines: [] };
    out.splice(p, 1, ...parts);
    p += parts.length - 1;
    changed = true;
  }
  return changed ? out : null;
}

// the most squads a block's items have standing at once: placed and not yet waited for in full
export function mostStanding(items) {
  const up = new Set();
  let most = [];
  for (const it of items) {
    if (it.kind === "place") {
      it.squads.forEach((s) => up.add(s));
      if (up.size > most.length) most = [...up];
    } else if (it.kind === "wait") it.squads.forEach((s) => up.delete(s));
  }
  return most.length;
}

// One script's text with its rows applied: { text, why: Map row -> "" or why it does not hold }.
export function applyRows(text, list) {
  const parsed = parse(text);
  const script = flags(text);
  const why = new Map();
  const byBlock = new Map();
  for (const r of list) {
    if (r.left) continue;
    const found = parsed.blocks.flatMap((b) => placements(b.items, r.later).map(() => b));
    if (found.length !== 1) {
      why.set(r, found.length ? "placed more than once" : "placed by the script's own helper, loop or branch");
      continue;
    }
    if (!byBlock.has(found[0])) byBlock.set(found[0], []);
    byBlock.get(found[0]).push(r);
  }
  let changed = false;
  let low = false;
  for (const [block, group] of byBlock) {
    const done = applyItems(block.items, group, script);
    for (const [r, reason] of done.why) why.set(r, reason);
    if (!done.changed) continue;
    block.items = done.items;
    changed = true;
    low ||= done.low;
  }
  let out = changed ? emit(parsed, text) : text;
  if (low) out = addLow(out);
  return { text: out, why };
}

function edit(file, change) {
  const raw = readFileSync(file, "utf8");
  const crlf = raw.includes("\r\n");
  const out = change(raw.replace(/\r\n/g, "\n"));
  const text = crlf ? out.replace(/\n/g, "\r\n") : out;
  if (text !== raw) writeFileSync(file, text);
}

// the folder of a world's script: <world>/es/<set>/ (its classes) or <world>/es/<set>/<set>/ (its bundles)
export function scriptDir(out, world, script) {
  for (const set of [world, ...["_l32", "_l34", "_l35"].map((l) => world + l)]) {
    for (const dir of [`${out}/${world}/es/${set}/${set}`, `${out}/${world}/es/${set}`]) if (existsSync(`${dir}/${script}`)) return dir;
  }
  return null;
}

// Applies every row to the scripts under `out`; returns Map row -> "" or why the row does not hold.
export function applyWaves(out = process.env.D1_STRIKE_GEN_OUT ?? SCRIPTS, list = rows()) {
  const why = new Map();
  const byFile = new Map();
  for (const r of list) {
    if (r.left || !existsSync(`${out}/${r.world}/es`)) continue;
    const key = `${r.world}\t${r.script}`;
    if (!byFile.has(key)) byFile.set(key, []);
    byFile.get(key).push(r);
  }
  for (const [key, group] of byFile) {
    const [world, script] = key.split("\t");
    const dir = scriptDir(out, world, script);
    if (!dir) {
      group.forEach((r) => why.set(r, "no such script"));
      continue;
    }
    edit(`${dir}/${script}`, (text) => {
      const done = applyRows(text, group);
      for (const [r, reason] of done.why) why.set(r, reason);
      return done.text;
    });
  }
  return why;
}
