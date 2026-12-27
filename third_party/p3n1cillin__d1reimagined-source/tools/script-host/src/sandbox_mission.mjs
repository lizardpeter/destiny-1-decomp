// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// A world's mission as the sandbox takes it apart and puts it back (sandbox/draft_ops.js has the draft's shape).
// Taking apart reads the statements of each phase script's main(); compiling writes a copy of the world's scripts in
// which only the phases that differ are rewritten, so hand-written parts are kept word for word and an unchanged
// draft is the original, byte for byte.

import { cpSync, existsSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, writeFileSync } from "node:fs";
import { dirname, join, relative } from "node:path";
import { allSteps, CONDITIONS, TEMPLATES, VERBS } from "../sandbox/draft_ops.js";

export const NAME = /^[a-z0-9][a-z0-9-]{1,31}$/;
const MEMBER = /^\w*$/;

// Every script of a world: [{ path (relative, "/"), text }].
function scriptFiles(worldDir) {
  return readdirSync(join(worldDir, "es"), { recursive: true, withFileTypes: true })
    .filter((e) => e.isFile() && /\.es[up]?$/.test(e.name))
    .map((e) => {
      const full = join(e.parentPath, e.name);
      return { path: relative(worldDir, full).replaceAll("\\", "/"), name: e.name, text: readFileSync(full, "utf8") };
    });
}

const PHASE_LINE = /^@phase\(\s*"([^"]+)"\s*,\s*"?(\w+)"?\s*\)/;
const DECLARATION = /^((?:static\s+)?[\w<>, ]+?)\s+(\w+)(?:\s*=.*|\s+bind\(.*\))?\s*(?:#.*)?$/;
const BLOCK = /^(?:script|def)\s+(\w+)\s*\(/;

// Top-level declarations of a script file: name -> type.
export function declarations(text) {
  const out = new Map();
  for (const line of text.split(/\r?\n/)) {
    const m = !/^(\s|#|@|script\b|def\b)/.test(line) && DECLARATION.exec(line);
    if (m) out.set(m[2], m[1]);
  }
  return out;
}

// The text of each script or def of a file, by name.
function blocks(text) {
  const out = new Map();
  let name;
  for (const line of text.split(/\r?\n/)) {
    const start = BLOCK.exec(line);
    if (start) name = start[1];
    else if (/^[^\s#]/.test(line)) name = undefined;
    if (name) out.set(name, `${out.get(name) ?? ""}${line}\n`);
  }
  return out;
}

// { before (up to and with the "script main():" line), body: statements, after }.
export function parseMain(text) {
  const lines = text.split("\n").map((l) => l.replace(/\r$/, ""));
  const at = lines.findIndex((l) => /^script main\(\):/.test(l));
  if (at < 0) return undefined;
  if (!/^script main\(\):\s*(#.*)?$/.test(lines[at])) return undefined;
  let end = at + 1;
  while (end < lines.length && (lines[end].trim() === "" || /^\s/.test(lines[end]))) end++;
  while (end > at + 1 && lines[end - 1].trim() === "") end--;
  const inner = lines.slice(at + 1, end);
  const unit = /^\s+/.exec(inner.find((l) => l.trim() !== "") ?? "    ")?.[0] ?? "    ";
  const body = [];
  let open = false; // the last entry holds only comments so far
  for (const line of inner) {
    const code = line.startsWith(unit) ? line.slice(unit.length) : line.trim();
    const comment = code.startsWith("#");
    const inside = /^(\s|elif\b|else\b)/.test(code) || code === "";
    if (body.length === 0 || (!inside && !open)) body.push(code);
    else body[body.length - 1] += `\n${code}`;
    if (!inside) open = comment;
  }
  return { before: lines.slice(0, at + 1), body: body.filter((s) => s.trim() !== "" && s.trim() !== "pass"), after: lines.slice(end) };
}

export function readWorld(worldDir, world) {
  const files = scriptFiles(worldDir);
  const root = files.find((f) => f.name === `${world}.es` && f.text.includes("@activity("));
  if (!root) throw new Error(`no root script of ${world}`);
  const lines = root.text.split(/\r?\n/);
  const classes = new Map(); // phase -> class
  for (const line of lines) {
    const m = /^(\w+) (\w+)$/.exec(line);
    if (m) classes.set(m[2], m[1]);
  }
  const phases = lines.map((l) => PHASE_LINE.exec(l)).filter(Boolean).map(([, phase, region]) => {
    const file = files.find((f) => f.name === `${classes.get(phase)}.esp`);
    return { phase, region, className: classes.get(phase), file, main: file && parseMain(file.text) };
  });
  // Encounters and helpers, by the name a handle gives them.
  const units = new Map(files.filter((f) => f.name.endsWith(".es")).map((f) => [f.name.slice(0, -3), { path: f.path, text: f.text, decls: declarations(f.text), blocks: blocks(f.text) }]));
  return { world, root, phases, units, files };
}

// The draft of the mission as it is: one step a phase, one item a statement.
export function takeApart(info, name = info.world) {
  let step = 0;
  let item = 0;
  return {
    v: 1, name, world: info.world, title: name,
    phases: info.phases.map((p) => ({
      phase: p.phase,
      steps: [{ id: `s${++step}`, title: p.phase, off: false, items: (p.main?.body ?? []).map((code) => ({ id: `i${++item}`, code })) }],
    })),
  };
}

// What a statement touches, read from the script text: following calls into its own file and into encounters.
const KIND_OF_DECL = [
  [/^squad$/, "squads"], [/^squad_member$/, "members"], [/^player_trigger$|^player_monitor$/, "triggers"],
  [/^object$|interactable|device/, "objects"], [/^sequence$/, "lines"], [/^cinematic$/, "films"],
  [/player_objective|_goto_nav$|_objective_nav$|_objective$/, "goals"],
];

// The scripts and defs of other files that a statement runs, as [unit, block], go to `reached`.
export function usesOf(info, phase, code, reached) {
  const out = Object.fromEntries(KIND_OF_DECL.map(([, k]) => [k, new Set()]));
  const own = info.phases.find((p) => p.phase === phase);
  const mine = own?.file && { decls: declarations(own.file.text), blocks: blocks(own.file.text) };
  const seen = new Set();
  const walk = (unit, text, at) => {
    const clean = text.replace(/#.*$/gm, "");
    for (const [, word, member] of clean.matchAll(/(?<![\w.])([A-Za-z_]\w*)(?:\[[^\]]*\])?(?:\.(\w+))?/g)) {
      const type = unit.decls.get(word) ?? unit.decls.get(word.replace(/_\d+$/, ""));
      if (type) {
        const base = /(?:static_array|dynamic_array)<\s*(\w+)/.exec(type)?.[1] ?? type;
        const kind = KIND_OF_DECL.find(([find]) => find.test(base))?.[1];
        // "objective" alone is an AI objective, not a goal the player sees.
        if (kind && base !== "objective") out[kind].add(word);
        if (type === "encounter_handle" && member && info.units.has(word)) follow(info.units.get(word), word, member);
      } else if (unit.blocks.has(word)) follow(unit, at, word);
    }
  };
  const follow = (unit, at, name) => {
    const key = `${at ?? ""} ${name}`;
    if (seen.has(key) || !unit.blocks.has(name)) return;
    seen.add(key);
    if (at) reached?.push([at, name]);
    walk(unit, unit.blocks.get(name), at);
  };
  if (mine) walk(mine, code);
  return Object.fromEntries(Object.entries(out).map(([k, v]) => [k, [...v]]));
}

// ---- Placements in encounter scripts -----------------------------------------------------------------------------

// The body of a script or def: lines [start, end) of the file.
export function blockRange(lines, name) {
  const at = lines.findIndex((l) => BLOCK.exec(l)?.[1] === name);
  if (at < 0) return undefined;
  let end = at + 1;
  while (end < lines.length && !/^[^\s#]/.test(lines[end])) end++;
  while (end > at + 1 && /^(#.*|\s*)$/.test(lines[end - 1])) end--;
  return { start: at + 1, end };
}

export const linesOfBlock = (unit, name) => {
  const lines = unit.text.split(/\r?\n/);
  const range = blockRange(lines, name);
  return range && lines.slice(range.start, range.end);
};

const PLACEABLE = /^(?:static_array<\s*(squad|object)\b.*|(squad|object))$/;

// The groups and objects a unit declares: name -> { kind, array }.
export function placeable(unit) {
  return new Map([...unit.decls].flatMap(([name, type]) => {
    const m = PLACEABLE.exec(type);
    return m ? [[name, { kind: m[1] ?? m[2], array: Boolean(m[1]) }]] : [];
  }));
}

// The defs of a unit that place what they are given.
function placers(unit) {
  const out = new Set();
  for (let more = true; more;) {
    more = false;
    for (const [name, text] of unit.blocks) {
      const body = text.slice(text.indexOf("\n"));
      if (!out.has(name) && /^def /.test(text) && (/\.place\(/.test(body) || [...out].some((p) => new RegExp(`\\b${p}\\(`).test(body)))) {
        out.add(name);
        more = true;
      }
    }
  }
  return out;
}

// What each line places, as written there.
export function placements(unit, lines) {
  const known = placeable(unit);
  const calls = placers(unit);
  const is = (word) => known.has(word.replace(/\[.*$/, ""));
  return lines.map((line) => {
    const code = line.replace(/#.*$/, "");
    const own = /^\s*([\w[\]]+)\.(?:place|create)\(/.exec(code);
    if (own) return is(own[1]) ? [own[1]] : [];
    const call = /^\s*(\w+)\((.*)\)\s*$/.exec(code);
    return call && calls.has(call[1]) ? (call[2].match(/\w+(?:\[\w+\])?/g) ?? []).filter(is) : [];
  });
}

export const encounterLines = (info, draft, unit, block) => draft.encounters?.find((e) => e.unit === unit && e.block === block)?.lines ?? linesOfBlock(info.units.get(unit), block);

// The blocks with placements that a statement of a phase runs: ["unit/block"].
export function threadsOf(info, phase, code) {
  const reached = [];
  usesOf(info, phase, code, reached);
  return reached.filter(([unit, block]) => {
    const lines = linesOfBlock(info.units.get(unit), block);
    return lines && placements(info.units.get(unit), lines).some((p) => p.length);
  }).map(([unit, block]) => `${unit}/${block}`);
}

// ---- Rows as members ---------------------------------------------------------------------------------------------

const MEMBER_TYPE = { squad: "squad", trigger: "player_trigger", object: "object", sequence: "sequence", film: "cinematic", objective: "player_objective", member: "squad_member", monitor: "player_monitor" };

// How a script can name a row: { name, phase (null: any) } or { reason }.
export function declarable(row, phases) {
  const dot = row.name.indexOf(".");
  const phase = dot > 0 && phases.includes(row.name.slice(0, dot)) ? row.name.slice(0, dot) : null;
  const name = phase ? row.name.slice(dot + 1) : row.name;
  if (name.startsWith("0x")) return { reason: "its name is not known, so no script can say it" };
  if (!/^\w+$/.test(name)) return { reason: "it is a part of a larger member; use that member's own item" };
  return { name, phase };
}

// ---- Compiling ---------------------------------------------------------------------------------------------------

// The draft, checked at the boundary: only known phases, verbs and conditions, and member names that are names.
export function checkShape(draft, info) {
  const bad = (why) => {
    throw new Error(`not a draft: ${why}`);
  };
  if (draft?.v !== 1 || draft.world !== info.world || !NAME.test(draft.name ?? "") || !Array.isArray(draft.phases)) bad("header");
  const phases = new Set();
  const ids = new Set();
  for (const p of draft.phases) {
    if (!info.phases.some((x) => x.phase === p.phase) || phases.has(p.phase) || !Array.isArray(p.steps)) bad(`phase ${p.phase}`);
    phases.add(p.phase);
    for (const step of p.steps) {
      if (!/^s\d+$/.test(step.id) || ids.has(step.id) || !Array.isArray(step.items)) bad("step");
      ids.add(step.id);
      for (const item of step.items) {
        if (!/^i\d+$/.test(item.id) || ids.has(item.id)) bad("item id");
        ids.add(item.id);
        if (typeof item.code === "string") continue;
        if (item.do) {
          if (!Object.hasOwn(VERBS, item.do.verb) || !MEMBER.test(item.do.row ?? "")) bad("action");
        } else if (!["all", "any"].includes(item.wait?.mode) || !Array.isArray(item.wait.conds)) bad("item");
        else {
          for (const c of item.wait.conds) {
            const numbers = [c.n, c.seconds, c.fraction].every((x) => x === undefined || (Number.isFinite(x) && x >= 0));
            if (!Object.hasOwn(CONDITIONS, c.type) || !MEMBER.test(c.row ?? "") || !numbers) bad("condition");
          }
        }
      }
    }
  }
  const blocksSeen = new Set();
  for (const e of draft.encounters ?? []) {
    const unit = info.units.get(e?.unit);
    if (!unit || blocksSeen.has(`${e.unit}/${e.block}`) || !linesOfBlock(unit, e.block)) bad(`encounter ${e?.unit}`);
    blocksSeen.add(`${e.unit}/${e.block}`);
    // indented statements and comments only: nothing that would end the block
    if (!Array.isArray(e.lines) || !e.lines.every((l) => typeof l === "string" && /^(\s|#|$)/.test(l) && !/[\r\n]/.test(l))) bad("encounter lines");
  }
  return draft;
}

const isGoalMember = (type) => type && type !== "player_objective" && /_goto_nav$|_objective_nav$|_objective$/.test(type);

// One item as script statements; `need(type, name, extra)` declares what they name.
function statements(item, need, typeOf) {
  if (typeof item.code === "string") return item.code.split("\n");
  if (item.do) {
    const { verb, row } = item.do;
    if (verb === "complete") return ["set_activity_complete()"];
    if (!row) return [];
    if (verb === "goal" || verb === "goal_done") {
      need("player_objective", row);
      if (isGoalMember(typeOf(row))) return [`${row}.${verb === "goal" ? "announce" : "finish"}()`];
      return [`${row}.${verb === "goal" ? "set_active" : "set_complete"}()`];
    }
    need(MEMBER_TYPE[VERBS[verb].kind], row);
    const call = { place: "place()", remove: "remove()", line: "start()", film: "start()", open: "set_device_position(1)", close: "set_device_position(0)", create: "create()", delete: "delete_object()" }[verb];
    return [`${row}.${call}`];
  }
  const before = [];
  const terms = [];
  let seconds = 0;
  for (const c of item.wait.conds) {
    if (c.type === "seconds") {
      seconds = item.wait.mode === "any" && seconds ? Math.min(seconds, c.seconds) : Math.max(seconds, c.seconds ?? 0);
      continue;
    }
    if (!c.row) continue;
    need(MEMBER_TYPE[CONDITIONS[c.type].kind], c.row);
    if (c.type === "reach") {
      before.push(`${c.row}.reset()`);
      terms.push(`${c.row}.is_triggered()`);
    } else if (c.type === "dead") terms.push(`${c.row}.was_reported_alive() and ${c.row}.alive_count() <= ${Math.trunc(c.n ?? 0)}`);
    else if (c.type === "use") {
      need("interactable", `${c.row}_use`, `${c.row}_use.import_only_bind(${c.row})`);
      before.push(`${c.row}.create()`, `${c.row}_use.enable_all_players()`);
      terms.push(`${c.row}_use.is_active()`);
    } else if (c.type === "boss") terms.push(`${c.row}.get_health_fraction() <= ${c.fraction ?? 0.5}`);
    else terms.push(`${c.row}.is_done()`);
  }
  const joined = terms.map((t) => (terms.length > 1 && t.includes(" and ") ? `(${t})` : t)).join(item.wait.mode === "any" ? " or " : " and ");
  if (!terms.length) return seconds ? [`sleep(${seconds})`] : before;
  if (!seconds) return [...before, `sleep_until(${joined})`];
  if (item.wait.mode === "any") return [...before, `sleep_until_timeout(${joined}, ${seconds})`];
  return [...before, `sleep(${seconds})`, `sleep_until(${joined})`];
}

// The new text of a phase script, or undefined when the draft's phase is the original.
export function phaseText(original, steps) {
  const { main, file } = original;
  if (!main) return undefined;
  const declared = declarations(file.text);
  const added = new Map(); // name -> line
  const imports = [];
  const need = (type, name, bind) => {
    if (declared.has(name) || added.has(name)) return;
    added.set(name, `${type} ${name}`);
    if (bind) imports.push(bind);
  };
  const typeOf = (name) => declared.get(name);
  const parts = steps.filter((s) => !s.off).map((s) => ({ id: s.id, lines: s.items.flatMap((i) => statements(i, need, typeOf)) }));
  const body = parts.flatMap((p) => p.lines);
  // Several steps are written out even with the same statements: each says when it starts.
  if (parts.length < 2 && added.size === 0 && body.join("\n") === main.body.join("\n")) return undefined;
  // A phase of several steps says which one runs, for the sandbox's timeline.
  const marked = parts.flatMap((p) => (parts.length > 1 ? [`print("draft-step ${p.id}")`, ...p.lines] : p.lines));
  const before = [...main.before];
  const first = before.findIndex((l) => /^(@|script |def )/.test(l));
  before.splice(first, 0, ...added.values(), ...(added.size ? [""] : []));
  const after = [...main.after];
  if (imports.length > 0) {
    const at = after.findIndex((l) => /^def user_import\(\):/.test(l));
    if (at >= 0) after.splice(at + 1, 0, ...imports.map((l) => `    ${l}`));
    else after.push("", "def user_import():", ...imports.map((l) => `    ${l}`));
  }
  const code = (marked.length ? marked : ["pass"]).flatMap((s) => s.split("\n")).map((l) => (l ? `    ${l}` : l));
  return ["# Changed in the mission sandbox.", ...before, ...code, ...after].join("\n").replace(/\n*$/, "\n");
}

function rootText(info, draft) {
  const kept = draft.phases.filter((p) => p.steps.some((s) => !s.off)).map((p) => p.phase);
  if (kept.join() === info.phases.map((p) => p.phase).join()) return undefined;
  if (kept.length === 0) throw new Error("every step is switched off");
  const lines = info.root.text.split(/\r?\n/);
  const phaseLines = new Map(lines.map((l) => [PHASE_LINE.exec(l)?.[1], l]).filter(([name]) => name));
  const first = info.phases.find((p) => p.phase === kept[0]);
  let placed = false;
  return lines.flatMap((line) => {
    const phase = PHASE_LINE.exec(line)?.[1];
    if (phase) {
      if (placed) return [];
      placed = true;
      return kept.map((name) => phaseLines.get(name));
    }
    // The mission starts where its first phase plays.
    if (line.startsWith("@start_slice(")) return [`@start_slice("${first.region}", "${first.phase}")`];
    const member = /^(\w+) (\w+)$/.exec(line);
    if (member && info.phases.some((p) => p.phase === member[2]) && !kept.includes(member[2])) return [];
    return [line];
  }).join("\n");
}

// The scripts the draft changes, [{ path, text }], and which phases differ from the original.
export function changedFiles(draft, worldDir) {
  const info = readWorld(worldDir, draft.world);
  checkShape(draft, info);
  const changed = [];
  const files = [];
  for (const p of draft.phases) {
    const original = info.phases.find((x) => x.phase === p.phase);
    if (!p.steps.some((s) => !s.off)) continue;
    if (!original.main) {
      if (p.steps.length !== 1 || p.steps[0].items.length > 0) throw new Error(`${p.phase} has no main script of its own to change`);
      continue;
    }
    const text = phaseText(original, p.steps);
    if (text === undefined) continue;
    files.push({ path: original.file.path, text });
    changed.push(p.phase);
  }
  for (const [name, unit] of info.units) {
    const mine = (draft.encounters ?? []).filter((e) => e.unit === name && e.lines.join("\n") !== linesOfBlock(unit, e.block).join("\n"));
    if (!mine.length) continue;
    const lines = unit.text.split(/\r?\n/);
    // from the bottom up, so that the places above stay where they are
    for (const e of mine.map((e) => ({ ...e, ...blockRange(lines, e.block) })).sort((a, b) => b.start - a.start)) lines.splice(e.start, e.end - e.start, ...e.lines);
    files.push({ path: unit.path, text: lines.join("\n") });
  }
  const root = rootText(info, draft);
  if (root !== undefined) files.push({ path: info.root.path, text: root });
  return { info, files, changed, reordered: root !== undefined };
}

// Writes the draft's scripts to <outDir>/es.
export function compile(draft, worldDir, outDir) {
  const result = changedFiles(draft, worldDir);
  rmSync(join(outDir, "es"), { recursive: true, force: true });
  cpSync(join(worldDir, "es"), join(outDir, "es"), { recursive: true });
  for (const { path, text } of result.files) writeFileSync(join(outDir, path), text);
  return result;
}

// ---- Warnings ----------------------------------------------------------------------------------------------------

// What is wrong or odd, step by step. options: { rows (listRows), walk (walkMap), place(key), isBoss(row), rowReports }.
export function warnings(draft, info, options = {}) {
  const out = [];
  const rows = options.rows ?? [];
  const find = (phase, name) => rows.find((r) => r.name === `${phase}.${name}`) ?? rows.find((r) => r.name === name);
  const placed = new Set();
  let stood;
  for (const { step, phase } of allSteps(draft)) {
    if (step.off) continue;
    const warn = (text, item) => out.push({ step: step.id, item: item?.id, text });
    const own = info.phases.find((p) => p.phase === phase);
    const declared = own?.file ? declarations(own.file.text) : new Map();
    let bosses = 0;
    if (step.items.length === 0 && own?.main) warn("nothing happens in this step");
    for (const item of step.items) {
      const names = item.do ? [item.do] : (item.wait?.conds ?? []);
      for (const x of names) {
        const kind = item.do ? VERBS[x.verb].kind : CONDITIONS[x.type].kind;
        if (!kind) continue;
        if (!x.row) {
          warn("pick what this is about", item);
          continue;
        }
        const row = find(phase, x.row);
        if (!declared.has(x.row) && !row) warn(`this world has no row named ${x.row} that ${phase} can use`, item);
        if (x.verb === "place") {
          placed.add(x.row);
          if (row && options.isBoss?.(row.row) && ++bosses > 1) warn("two bosses are placed in one step", item);
        }
        if ((x.type === "dead" || x.type === "boss") && !placed.has(x.row.split("__")[0])) warn(`it waits for ${x.row}, which no step before places`, item);
        if (x.type === "boss" && !options.rowReports) warn("the game reports boss health only in raids, so this wait would never end here", item);
        if (x.type === "reach" && row && options.walk) {
          const at = options.place?.(row.key);
          if (at && stood && options.walk.path(stood, at) === null) warn(`the walk map does not join this place to the one before (${x.row})`, item);
          if (at) stood = at;
        }
      }
      if (typeof item.code === "string" && own?.main) for (const sq of usesOf(info, phase, item.code).squads) placed.add(sq);
    }
  }
  return out;
}

// ---- Drafts and mods on disk ---------------------------------------------------------------------------------------

const writeAtomic = (path, text) => {
  mkdirSync(dirname(path), { recursive: true });
  writeFileSync(`${path}.tmp`, text);
  renameSync(`${path}.tmp`, path);
};

const named = (name) => {
  if (!NAME.test(name ?? "")) throw new Error("a name is 2 to 32 of a-z, 0-9 and -");
  return name;
};

export const draftDir = (data, name) => join(data, "drafts", named(name));

export function saveDraft(data, draft) {
  writeAtomic(join(draftDir(data, draft.name), "draft.json"), JSON.stringify(draft, null, 1));
}

// the folder names the draft: one from somebody else must not be saved over another of yours
export const loadDraft = (data, name) => ({ ...JSON.parse(readFileSync(join(draftDir(data, name), "draft.json"), "utf8")), name });

export function listDrafts(data) {
  const dir = join(data, "drafts");
  if (!existsSync(dir)) return [];
  return readdirSync(dir).filter((n) => NAME.test(n) && existsSync(join(dir, n, "draft.json"))).map((name) => {
    const { world, title } = loadDraft(data, name);
    return { name, world, title };
  });
}

const MAIN = "// Nothing to run: this mod is its mission scripts (missions/).\n";

// mods/<id>/: mod.json, a main.js the mod rules ask for, and the mission's scripts. Only a mod made here is replaced.
export function exportMod(draft, worldDir, modsDir, id = draft.name) {
  const dir = join(modsDir, named(id));
  if (existsSync(dir) && !(existsSync(join(dir, "main.js")) && readFileSync(join(dir, "main.js"), "utf8") === MAIN)) throw new Error(`there is another mod named ${id}`);
  compile(draft, worldDir, join(dir, "missions", draft.world));
  const mod = {
    id, name: draft.title || id, version: "1.0.0", author: "", description: `A mission changed in the sandbox: ${draft.world}.`,
    licence: "GPL-2.0-or-later", game: "56578", api: 1, main: "main.js", servers: ["this-pc", "test"],
    missions: [{ world: draft.world, title: draft.title || id }],
  };
  writeAtomic(join(dir, "mod.json"), JSON.stringify(mod, null, 2));
  writeAtomic(join(dir, "main.js"), MAIN);
  return dir;
}

export { TEMPLATES };
