// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Every row a recording of the original orders to a position other than 0 is ordered by the script of the same world, unless
// recorded_data.mjs says why not. The first half reads the scripts (no content export needed). The second replays each world
// recorded.mjs writes into and sees the order come out, which a row the script cannot bind would not; it needs the private
// content export (D1_BUNDLES_DIR) and a BullShcript checkout and skips without them. Offline: nothing here is seen in game.

import assert from "node:assert/strict";
import { existsSync, readdirSync, readFileSync } from "node:fs";
import { basename, dirname, join, resolve } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { findBullshcript, loadBullshcript } from "../src/bullshcript.mjs";
import { IncidentTable } from "../src/incidents.mjs";
import { ScriptSet, synthesiseLifetimeBinders } from "../src/scripts.mjs";
import { ActivitySession, bundlesPathFor, readBundlesFile } from "../src/session.mjs";
import { reason } from "../tools/strike-gen/recorded.mjs";
import { AT_ZERO, RECORDED, SITES } from "../tools/strike-gen/recorded_data.mjs";
import { fnv1 } from "../tools/strike-gen/h.mjs";

const SCRIPTS = resolve(dirname(fileURLToPath(import.meta.url)), "../../../ps4/scripts/56578");
const VERB = /([A-Za-z_][\w.]*(?:\[\w+\])?)\.(?:set_device_position|snap_device_position|set_position|open|scan)\s*\(\s*([^)]*)\)/g;
const bare = (name) => name.split(".").at(-1).replace(/\[\w+\]$/, "");

const filesOf = (dir) => readdirSync(dir, { withFileTypes: true }).flatMap((e) =>
  (e.isDirectory() ? filesOf(join(dir, e.name)) : [join(dir, e.name)]));

const codeOf = (file) => readFileSync(file, "utf8").replace(/\r/g, "").split("\n").map((l) => l.split("#")[0]).join("\n");
const bundleOf = (code) => {
  const declared = /^@activity_bundle\(\s*(0x[0-9a-fA-F]+|"[^"]+")/m.exec(code)?.[1];
  return declared === undefined ? undefined : declared.startsWith("0x") ? Number(declared) >>> 0 : fnv1(declared.slice(1, -1));
};
// the root lists the phases' mission files in the order they are played: class -> phase instance
const missionsOf = (root) => [...root.matchAll(/^(\w+_mission\d+) (\w+)$/gm)].map((m) => [m[1], m[2]]);

// without the methods of a bundle's file that no script of the world calls: what they order is never sent
function reached(code, all) {
  return code.replace(/^def (\w+)\(.*\n(?:(?:[ \t].*)?\n)*/gm, (body, name) =>
    (name === "user_import" || all.some((other) => new RegExp(`(?<!def )\\b${name}\\(`).test(other)) ? body : ""));
}

// the names a world's scripts order, each with the bundle of the file that does (undefined: a class or a mission file) and,
// for a phase's mission file, the phase it is
function ordered(world) {
  const out = [];
  const files = filesOf(join(SCRIPTS, world, "es")).map((file) => [file, `${codeOf(file)}\n`]);
  const phaseOf = new Map(files.filter(([f]) => f.endsWith(".es")).flatMap(([, code]) => missionsOf(code).map(([cls, p]) => [`${cls}.esp`, p])));
  for (const [file, all] of files) {
    const bundle = bundleOf(all);
    const code = bundle === undefined ? all : reached(all, files.map(([, c]) => c));
    const names = new Set();
    const full = new Set();
    for (const [, ref, arg] of code.matchAll(VERB)) if (!/^0(\.0)?$/.test(arg.trim())) { names.add(bare(ref)); full.add(ref); }
    // `for door in d_door:` / `for x in [a, b]:` over an ordered variable orders what is listed
    for (const [, each, list] of code.matchAll(/\bfor\s+(\w+)\s+in\s+(\[[^\]]*\]|\w+)\s*:/g)) {
      if (names.has(each)) for (const n of list.match(/[A-Za-z_]\w*/g) ?? []) names.add(n);
    }
    // a helper given several rows at once: open_gate(a, b) or open_doors([a, b])
    if (names.size) {
      for (const [, list] of code.matchAll(/(?:\[|\()([^()[\]\n]*,[^()[\]\n]*)(?:\]|\))/g)) for (const n of list.match(/[A-Za-z_]\w*/g) ?? []) names.add(n);
    }
    const phase = phaseOf.get(basename(file));
    for (const n of names) out.push([bundle, n, phase, [...full].filter((r) => bare(r) === n)]);
  }
  const activity = bundleOf(codeOf(join(SCRIPTS, world, "es", world, `${world}.es`)));
  return { have: out, phases: new Set(phaseOf.values()), activity };
}

// where a SITES entry's orders are written and called, in one folder of scripts of its world; returns what is wrong
function placement(world, variant, [, num, bundle, names, after]) {
  const top = join(SCRIPTS, world, "es", variant);
  const read = (file) => `${codeOf(file)}\n`;
  const root = read(join(top, `${variant}.es`));
  const missions = missionsOf(root);
  const mission = (cls) => read(join(top, variant, `${cls}.esp`));
  const main = (code) => code.slice(code.indexOf("\nscript main():")).split("\n").map((l) => l.trim());
  const follows = (lines, line) => {
    const at = lines.indexOf(line);
    return at >= 0 && (!after || (lines.indexOf(after) >= 0 && at > lines.indexOf(after)));
  };
  const scripts = [join(top, `${variant}.es`), ...filesOf(join(top, variant))].filter((f) => /\.esp?$/.test(f));
  const wrong = [];
  for (const full of names.split(" ")) {
    const dot = full.indexOf(".");
    const own = missions.findIndex(([, p]) => p === full.slice(0, dot));
    if (dot > 0 && own >= 0) {
      const ref = full.slice(dot + 1);
      const line = main(mission(missions[own][0])).find((l) => l.startsWith(`${ref}.set_device_position(`));
      if (own + 1 !== num || !follows(main(mission(missions[own][0])), line)) wrong.push(`${full}: not ordered in main() of phase ${num}`);
      continue;
    }
    const method = num ? `open_recorded_${num}` : "open_recorded";
    const row = full.replace(/[.[\]]/g, "\\$&");
    const bodyOf = (code, name) => new RegExp(`^def ${name}\\(\\):\\n((?: .*\\n)*)`, "m").exec(code)?.[1] ?? "";
    const home = scripts.find((f) => f.endsWith(".es") && bundleOf(read(f)) === bundle
      && new RegExp(`^ +${row}\\.set_device_position\\(`, "m").test(bodyOf(read(f), method)));
    if (!home) { wrong.push(`${full}: no ${method}() of its bundle orders it`); continue; }
    const creates = (name) => new RegExp(`^ +${row}\\.create\\(\\)`, "m").test(bodyOf(read(home), name));
    if (!num) {
      if (!creates(method)) wrong.push(`${full}: ${method}() does not make it`);
      if (!read(home).includes(`\n    ${method}()\n`)) wrong.push(`${full}: ${method}() is not called as the world starts`);
      continue;
    }
    const [cls] = missions[num - 1];
    const calledByPhase = (name) => {
      const call = `${basename(home, ".es")}.${name}()`;
      const callers = scripts.filter((f) => read(f).split("\n").some((l) => l.trim() === call)).map((f) => basename(f));
      if (callers.join() !== `${cls}.esp`) wrong.push(`${full}: ${call} is called by [${callers}], not by phase ${num}`);
      return call;
    };
    if (!follows(main(mission(cls)), calledByPhase(method))) wrong.push(`${full}: ${method}() is not called in main() of phase ${num}${after ? ` after ${after}` : ""}`);
    // a row the recordings have at 0 is made as the phase starts, before any wait; any other is made where it is opened
    const made = `make_recorded_${num}`;
    const early = Boolean(after) && (AT_ZERO[world]?.[`0x${bundle.toString(16).padStart(8, "0")}`]?.split(" ").includes(full) ?? false);
    if (creates(made) !== early || creates(method) === early) wrong.push(`${full}: ${early ? `not made by ${made}() ahead of its step` : `not made by ${method}() as it is opened`}`);
    if (early) {
      const lines = main(mission(cls));
      const at = lines.indexOf(calledByPhase(made));
      if (at < 0 || lines.slice(0, at).some((l) => /\bsleep(?:_until(?:_timeout)?)?\(/.test(l))) wrong.push(`${full}: ${made}() is not called as phase ${num} starts`);
    }
  }
  return wrong;
}

describe("recorded opening orders", () => {
  it("are written in, and called by, the phase SITES names", () => {
    const wrong = SITES.flatMap((site) => readdirSync(join(SCRIPTS, site[0], "es")).filter((v) => v.startsWith(site[0]))
      .flatMap((variant) => placement(site[0], variant, site).map((w) => `${variant} ${w}`)));
    assert.deepEqual(wrong, []);
  });

  for (const [world, bundles] of Object.entries(RECORDED)) {
    it(`${world} orders them, or says why not`, () => {
      assert.ok(existsSync(join(SCRIPTS, world, "es")), `${world} has no scripts`);
      const { have, phases, activity } = ordered(world);
      const missing = [];
      for (const [hex, names] of Object.entries(bundles)) {
        for (const name of names.split(" ")) {
          if (reason(world, name)) continue;
          // `phase.row` is that phase's file's (two phases' o_door are two rows) or is ordered by its full name; a mission file's
          // other rows are the activity bundle's, so it orders no other bundle's row of the same name
          const [prefix] = name.split(".");
          const own = name.includes(".") && phases.has(prefix);
          if (!have.some(([b, n, phase, refs]) => n === bare(name) && (phase === undefined
            ? (b === undefined || b === Number(hex)) && (!own || b === undefined || refs.some((r) => r.startsWith(`${prefix}.`)))
            : own ? phase === prefix : Number(hex) === activity))) missing.push(`${hex} ${name}`);
        }
      }
      assert.deepEqual(missing, []);
    });
  }

  it("writes only recorded rows it has no reason to leave out", () => {
    for (const [world, , bundle, names] of SITES) {
      const recorded = RECORDED[world]?.[`0x${bundle.toString(16).padStart(8, "0")}`]?.split(" ") ?? [];
      for (const name of names.split(" ")) {
        assert.ok(recorded.includes(name), `${world}: ${name} is not a recorded row`);
        assert.equal(reason(world, name), undefined, `${world}: ${name}`);
      }
    }
  });
});

// the rows (bundle:name) a replay orders to position 1, lab assist releasing the player-only waits, and its script errors
async function replayed(world) {
  process.env.D1_AH_SCRIPTS_DEVICE_ROWS = "1";
  const bs = await loadBullshcript();
  const bundles = readBundlesFile(bundlesPathFor(world, process.env));
  const names = new Map(bundles.bundles.flatMap((b) => b.rows.map((r) => [`${b.bundle >>> 0}:${r.typeId}:${r.typeIndex}`, r.name])));
  const synth = synthesiseLifetimeBinders(ScriptSet.fromDir(bs.api, join(SCRIPTS, world)), bundles);
  const session = await ActivitySession.create({
    activity: world,
    assist: { kinds: new Set(["squad", "trigger", "interactable", "cinematic", "ready"]), seconds: 20 },
    bs, bundles, emit: () => undefined, incidents: IncidentTable.load(), phaseIndex: 0, scripts: synth.scripts,
  });
  const opened = new Set(), errors = new Set();
  let ended = false;
  const take = (list) => {
    for (const m of list) {
      ended ||= m.type === "ended";
      if (m.type === "log" && /thread \S+ failed|is not a row/.test(m.text)) errors.add(m.text);
      if (m.type !== "rows") continue;
      // a device row's own change, or an object row's device
      for (const { item, kind, state } of m.changes) {
        if ((kind === "device" ? state.position : state.device?.position) > 0) {
          opened.add(`${item.bundle >>> 0}:${names.get(`${item.bundle >>> 0}:${item.typeId}:${item.typeIndex}`)}`);
        }
      }
    }
  };
  take(session.handle({ type: "start" }));
  take(session.handle({ key: "0", type: "player_spawned" }));
  // a patrol never ends; its orders are given as it starts
  const seconds = world.startsWith("ambient_") ? 60 : 7200;
  for (let tick = 1; tick <= seconds * session.tickHz && !ended; tick++) take(session.handle({ now: tick, type: "tick" }));
  return { opened, errors: [...errors] };
}

describe("recorded opening orders, replayed", () => {
  for (const world of new Set(SITES.map(([w]) => w))) {
    const skip = !findBullshcript() ? "no built BullShcript checkout (set D1_BULLSHCRIPT_DIR)" : !bundlesPathFor(world, process.env) ? "no content export (set D1_BUNDLES_DIR)" : false;
    if (skip) console.log(`# recorded_orders ${world} replay skipped: ${skip}`);
    it(`${world} sends them`, { skip }, async () => {
      const { opened, errors } = await replayed(world);
      const asked = SITES.filter(([w]) => w === world).flatMap(([, , bundle, names]) => names.split(" ").map((n) => `${bundle}:${n}`));
      assert.deepEqual(asked.filter((row) => !opened.has(row)), []);
      assert.deepEqual(errors, []);
    });
  }
});
