// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Reads a world's scripts for every device position they order: which row (by name), of which bundle, to what, and in which
// phases. It follows mission and encounter handles, class members, arrays, loops and helpers that take the row or the position.
// A position computed at run time, or a row it cannot follow, is listed with `position` or `name` undefined, never dropped.

import { readdirSync, readFileSync } from "node:fs";
import { basename, join } from "node:path";
import { fnv1 } from "../tools/strike-gen/h.mjs";

const ORDER = /(?<![\w.\]])([A-Za-z_][\w.]*(?:\[[^\]]*\][\w.]*)*)\.(?:set_device_position|snap_device_position)\((.*)\)\s*$/;
const CALL = /(?<![\w.\]])((?:[A-Za-z_]\w*(?:\[[^\]]*\])?\.)*)([A-Za-z_]\w*)\((.*)\)/g;

const filesOf = (dir) => readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
  (e.isDirectory() ? filesOf(join(dir, e.name)) : [join(dir, e.name)]));

const split = (text) => {
  const out = [];
  let depth = 0, at = 0;
  for (let i = 0; i < text.length; i++) {
    if ("([".includes(text[i])) depth++;
    else if (")]".includes(text[i])) depth--;
    else if (text[i] === "," && depth === 0) { out.push(text.slice(at, i).trim()); at = i + 1; }
  }
  if (text.slice(at).trim()) out.push(text.slice(at).trim());
  return out;
};

function parse(path) {
  const code = readFileSync(path, "utf8").replace(/\r/g, "").split("\n").map((l) => l.split("#")[0].trimEnd());
  const members = new Map(); // name -> { type, size }
  const methods = new Map(); // name -> { params, lines }
  let block, startup = false;
  for (const line of code) {
    const head = /^(?:def|script)\s+(\w+)\((.*)\)\s*:/.exec(line);
    if (head) {
      block = { params: split(head[2]).map((p) => p.split(/[=:]/)[0].trim()), lines: [] };
      methods.set(head[1], block);
      block.root = startup || head[1] === "main";
      startup = false;
      continue;
    }
    if (/^\s/.test(line) && block) { block.lines.push(line.trim()); continue; }
    if (line) block = undefined;
    if (/^@(startup|hard_wipe)/.test(line)) startup = true;
    const array = /^(?:static|dynamic)_array<\s*(\w+)\s*(?:,\s*(\d+))?\s*>\s+(\w+)/.exec(line);
    if (array) members.set(array[3], { type: array[1], size: Number(array[2] ?? 0) });
    else {
      const decl = /^(\w+)\s+(\w+)(?:\s|$)/.exec(line);
      if (decl) members.set(decl[2], { type: decl[1] });
    }
  }
  const declared = /^@activity_bundle\(\s*(0x[0-9a-fA-F]+|"[^"]+")/m.exec(code.join("\n"))?.[1];
  const bundle = declared === undefined ? undefined : declared.startsWith("0x") ? Number(declared) >>> 0 : fnv1(declared.slice(1, -1));
  return { path, members, methods, bundle };
}

// one folder of scripts (a world's variant): every order in it
function variantOrders(top, variant) {
  const files = new Map(filesOf(top).filter((f) => /\.es[pu]?$/.test(f))
    .map((f) => [basename(f).replace(/\.es[pu]?$/, ""), parse(f)]));
  const root = files.get(variant);
  const activity = root.bundle;
  const out = [];

  // the instances: each mission, each bundle's script, and the class members under them
  const instances = [];
  const add = (file, prefix, bundle, phase, depth) => {
    if (depth > 8) return;
    const self = { file, prefix, bundle, phase, children: new Map() };
    instances.push(self);
    for (const [name, { type, size }] of file.members) {
      const child = files.get(type);
      if (!child || child === file || file === root && child.path.endsWith(".esp")) continue;
      if (child.path.endsWith(".es")) continue; // a handle on another bundle's script: that script is its own instance
      for (const full of size ? Array.from({ length: size }, (_, i) => `${name}[${i}]`) : [name]) {
        self.children.set(full, add(child, `${prefix}${full}.`, bundle, phase, depth + 1));
      }
    }
    return self;
  };
  const missions = [...root.members].filter(([, m]) => files.get(m.type)?.path.endsWith(".esp"));
  const mains = new Map(); // script file of a handle -> instance
  missions.forEach(([name, { type }], i) => add(files.get(type), `${name}.`, activity, i + 1, 0));
  for (const [stem, file] of files) if (file.path.endsWith(".es")) mains.set(stem, add(file, "", file.bundle ?? activity, 0, 0));

  // the rows a reference names: [{ name, bundle, phaseRow }]
  const rows = (self, ref, scope, depth = 0) => {
    const [, head, index, rest] = /^(\w+)(?:\[([^\]]*)\])?(?:\.(.+))?$/.exec(ref) ?? [];
    if (head === undefined || depth > 8) return [undefined];
    if (scope.has(head)) {
      return scope.get(head).flatMap((value) => rows(self, `${value}${index === undefined ? "" : `[${index}]`}${rest ? `.${rest}` : ""}`, new Map(), depth + 1));
    }
    const member = self.file.members.get(head);
    const handle = !member && mains.get(head);
    if (handle) return rest ? rows(handle, rest, scope, depth + 1) : [undefined];
    if (!member) return [undefined];
    if (mains.has(member.type) && files.get(member.type) !== self.file) return rest ? rows(mains.get(member.type), rest, scope, depth + 1) : [undefined];
    const picks = member.size && (index === undefined || !/^\d+$/.test(index)) ? Array.from({ length: member.size }, (_, i) => `[${i}]`) : [index === undefined ? "" : `[${index}]`];
    return picks.flatMap((pick) => {
      const child = self.children.get(`${head}${pick}`);
      if (child) return rest ? rows(child, rest, new Map(), depth + 1) : [undefined];
      // a mission's row is its phase's, or the activity bundle's own
      return [{ name: `${self.prefix}${head}${pick}${rest ? `.${rest}` : ""}`, plain: self.file.path.endsWith(".esp") ? `${head}${pick}${rest ? `.${rest}` : ""}` : undefined, bundle: self.bundle }];
    });
  };

  // every value a position expression may have, following parameters to their callers
  const callers = (self, method) => instances.flatMap((from) => [...from.file.methods].flatMap(([caller, block]) =>
    block.lines.flatMap((line) => [...line.matchAll(CALL)].filter((m) => {
      if (m[2] !== method) return false;
      const receiver = m[1].slice(0, -1);
      if (!receiver) return from === self;
      const [first, ...more] = receiver.split(".");
      let at = from.children.get(first) ?? mains.get(from.file.members.get(first)?.type) ?? mains.get(first);
      for (const part of more) at = at?.children.get(part);
      return at === self || (!at && from.children.has(`${first.replace(/\[.*/, "")}[0]`) && self.file === from.children.get(`${first.replace(/\[.*/, "")}[0]`).file);
    }).map((m) => ({ from, caller, block, args: split(m[3]) })))));

  const values = (self, method, text, depth = 0) => {
    const expr = text.trim();
    if (/^-?\d+(\.\d+)?$/.test(expr)) return [Number(expr)];
    if (depth > 4 || !/^\w+$/.test(expr)) return [undefined];
    const block = self.file.methods.get(method);
    const at = block?.params.indexOf(expr) ?? -1;
    if (at >= 0) {
      const found = callers(self, method).flatMap((c) => (c.args[at] === undefined ? [undefined] : values(c.from, c.caller, c.args[at], depth + 1)));
      return found.length ? found : [undefined];
    }
    // a variable of the class, set from a method's parameter
    const set = [...self.file.methods].flatMap(([name, b]) => b.lines.map((l) => new RegExp(`^${expr} = (.+)$`).exec(l)?.[1]).filter(Boolean).map((rhs) => [name, rhs]));
    return set.length ? set.flatMap(([name, rhs]) => values(self, name, rhs, depth + 1)) : [undefined];
  };

  // what a method's loop variables and row parameters stand for
  const scopeOf = (self, method, block, depth = 0) => {
    const scope = new Map();
    for (const line of block.lines) {
      const alias = /^(\w+) = ([A-Za-z_]\w*(?:\[[^\]]*\])?(?:\.\w+(?:\[[^\]]*\])?)+)$/.exec(line);
      if (alias) scope.set(alias[1], [alias[2]]);
      const loop = /^for (\w+) in (.+):$/.exec(line);
      if (!loop) continue;
      const call = /^(\w+)\(\)$/.exec(loop[2])?.[1];
      const returned = self.file.methods.get(call)?.lines.map((l) => /^return (\[.*\])$/.exec(l)?.[1]).find(Boolean);
      const list = /^\[(.*)\]$/.exec(returned ?? loop[2]);
      if (list) scope.set(loop[1], split(list[1]));
      else if (self.file.members.has(loop[2])) scope.set(loop[1], [loop[2]]);
    }
    if (depth < 3) {
      block.params.forEach((param, i) => {
        if (!block.lines.some((l) => new RegExp(`(?<![\\w.])${param}(\\[[^\\]]*\\])?(\\.[\\w.]+)?\\.(set|snap)_device_position`).test(l))) return;
        const found = callers(self, method).filter((c) => c.from === self).flatMap((c) => {
          const outer = scopeOf(c.from, c.caller, c.block, depth + 1);
          const arg = c.args[i] ?? "";
          const list = /^\[(.*)\]$/.exec(arg);
          return (list ? split(list[1]) : [arg]).flatMap((a) => outer.get(a) ?? [a]);
        });
        if (found.length) scope.set(param, found);
      });
    }
    return scope;
  };

  // the phases whose mission reaches a method
  const phases = new Map(); // "instance#method" -> Set
  const ids = new Map(instances.map((s, i) => [s, i]));
  const walk = (self, method, phase, seen) => {
    const key = `${ids.get(self)}#${method}`;
    if (seen.has(key)) return;
    seen.add(key);
    (phases.get(key) ?? phases.set(key, new Set()).get(key)).add(phase);
    for (const line of self.file.methods.get(method)?.lines ?? []) {
      for (const [, path, name] of line.matchAll(CALL)) {
        const receiver = path.slice(0, -1);
        let at = self;
        if (receiver) {
          const [first, ...more] = receiver.split(".");
          at = self.children.get(first) ?? mains.get(self.file.members.get(first)?.type) ?? mains.get(first);
          for (const part of more) at = at?.children.get(part);
        }
        if (at?.file.methods.has(name)) walk(at, name, phase, seen);
      }
      const woken = /(?<![\w.])(\w+)\.(?:wake|restart)\(/.exec(line)?.[1];
      if (woken && self.file.methods.has(woken)) walk(self, woken, phase, seen);
    }
  };
  for (const self of instances) if (self.phase && self.file.path.endsWith(".esp")) walk(self, "main", self.phase, new Set());
  // what runs outside the missions (the activity's own script, startup scripts) is phase 0; a method nobody reaches orders nothing
  const roots = new Set();
  for (const self of instances) for (const [name, block] of self.file.methods) if (block.root && !self.file.path.endsWith(".esp")) walk(self, name, 0, roots);

  const done = new Set();
  for (const self of instances) {
    for (const [method, block] of self.file.methods) {
      const scope = scopeOf(self, method, block);
      for (const line of block.lines) {
        const order = ORDER.exec(line);
        if (!order || !phases.has(`${ids.get(self)}#${method}`)) continue;
        const where = [...phases.get(`${ids.get(self)}#${method}`)].filter(Boolean);
        for (const row of rows(self, order[1], scope)) {
          for (const position of values(self, method, order[2])) {
            const entry = { file: self.file.path, method, ref: order[1], name: row?.name, plain: row?.plain, bundle: row?.bundle, position, phases: where };
            const key = JSON.stringify([entry.file, entry.method, entry.ref, entry.name, entry.position]);
            if (!done.has(key)) { done.add(key); out.push(entry); }
          }
        }
      }
    }
  }
  return { orders: out, missions: missions.map(([name]) => name) };
}

// every order of a world's scripts; Prison of Elders has a folder of scripts for each of its levels
export function worldOrders(scripts, world) {
  const top = join(scripts, world, "es");
  return readdirSync(top).filter((v) => v.startsWith(world)).map((variant) => ({ variant, ...variantOrders(join(top, variant), variant) }));
}
