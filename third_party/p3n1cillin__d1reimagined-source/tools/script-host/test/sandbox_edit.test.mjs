// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later

import { strict as assert } from "node:assert";
import { execFileSync } from "node:child_process";
import { existsSync, mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { describe, it } from "node:test";
import { addItem, addPlacement, addStep, allSteps, movePlacement, moveItemTo, removeItem, removePlacement, setBlock } from "../sandbox/draft_ops.js";
import { loadBullshcript } from "../src/bullshcript.mjs";
import { editDraft, newProblems, outline, patch, undoDraft, unified } from "../src/sandbox_edit.mjs";
import {
  blockRange, changedFiles, encounterLines, linesOfBlock, loadDraft, placeable, placements, readWorld, saveDraft, takeApart, threadsOf,
} from "../src/sandbox_mission.mjs";
import { CLI, SCRIPTS } from "../tools/sandbox-cli.mjs";

const lines = (text) => text.replace(/\r/g, "").replace(/\n$/, "").split("\n");

// The patch put on the old text; every context and removed line must be there.
function apply(old, diff) {
  const a = lines(old);
  const out = [];
  let at = 0;
  for (const line of diff.split("\n").slice(2, -1)) {
    const hunk = /^@@ -(\d+),(\d+) /.exec(line);
    if (hunk) {
      const from = Number(hunk[1]) - (Number(hunk[2]) ? 1 : 0);
      out.push(...a.slice(at, from));
      at = from;
    } else if (line[0] === "+") out.push(line.slice(1));
    else {
      assert.equal(a[at], line.slice(1));
      if (line[0] === " ") out.push(a[at]);
      at++;
    }
  }
  return [...out, ...a.slice(at)];
}

describe("sandbox edits", () => {
  it("makes a diff that gives the new text", () => {
    const a = Array.from({ length: 30 }, (_, i) => `line ${i}`);
    for (const b of [a.slice(1), a.slice(0, -1), ["new", ...a], [...a, "new"], a.filter((_, i) => i !== 5 && i !== 20), [...a.slice(10), ...a.slice(0, 10)]]) {
      assert.deepEqual(apply(a.join("\n"), unified("f", a.join("\n"), b.join("\n"))), b);
    }
    assert.equal(unified("f", "a\r\nb\r\n", "a\nb\n"), "");
  });

  it("gives a removal in every world as a patch against its own scripts", () => {
    const worlds = readdirSync(SCRIPTS).filter((w) => existsSync(join(SCRIPTS, w, "es")));
    let patched = 0;
    let placing = 0; // worlds whose phases place a group or an object themselves
    for (const world of worlds) {
      const dir = join(SCRIPTS, world);
      const info = readWorld(dir, world);
      const whole = takeApart(info, "walk");
      assert.equal(patch(whole, dir), "", world);
      const items = allSteps(whole).flatMap(({ step }) => step.items);
      const own = items.find((i) => /^\w+\.(place|create)\(\)$/.test(i.code));
      if (own) placing++;
      const item = own ?? items.find((i) => /^[\w.()]+$/.test(i.code));
      if (!item) continue;
      const draft = removeItem(whole, item.id);
      const text = patch(draft, dir);
      assert.ok(text.includes(`\n-    ${item.code}\n`), `${world}: ${item.code}`);
      assert.match(text, /^# .*generator.*\n# \w+: removed /, world);
      assert.doesNotMatch(text, /mission sandbox\.|draft-step/, world);
      const { files } = changedFiles(draft, dir);
      for (const diff of text.split(/^(?=--- a\/)/m).slice(1)) {
        const path = diff.split("\n")[0].slice(`--- a/ps4/scripts/56578/${world}/`.length);
        const want = lines(files.find((f) => f.path === path).text).filter((l) => l !== "# Changed in the mission sandbox.");
        assert.deepEqual(apply(readFileSync(join(dir, path), "utf8"), diff), want, `${world} ${path}`);
      }
      patched++;
    }
    assert.ok(worlds.length > 90 && patched > 90 && placing > 20, `${patched} patched, ${placing} placing, of ${worlds.length}`);
    console.log(`${patched} of ${worlds.length} worlds patched; ${placing} place a group or object in a phase itself`);
  });

  // every encounter block the mission's steps run that places something: [{ unit, block, lines, places }]
  const threads = (info, draft) => [...new Set(draft.phases.flatMap((p) => p.steps.flatMap((s) => s.items.flatMap((i) => threadsOf(info, p.phase, i.code)))))]
    .map((key) => {
      const [unit, block] = key.split("/");
      const lines = encounterLines(info, draft, unit, block);
      return { unit, block, lines, places: placements(info.units.get(unit), lines) };
    });

  it("takes a placement out of an encounter in every world that has one, and the patch gives it", () => {
    const worlds = readdirSync(SCRIPTS).filter((w) => existsSync(join(SCRIPTS, w, "es")));
    let found = 0;
    for (const world of worlds) {
      const dir = join(SCRIPTS, world);
      const info = readWorld(dir, world);
      const whole = takeApart(info, "walk");
      const [t] = threads(info, whole);
      if (!t) continue;
      found++;
      const at = t.places.findIndex((p) => p.length);
      const draft = setBlock(whole, t.unit, t.block, removePlacement(t.lines, at, t.places[at][0]));
      const text = patch(draft, dir);
      assert.match(text, new RegExp(`\n# ${t.unit}\\.${t.block}: no longer places `), world);
      const { files } = changedFiles(draft, dir);
      assert.equal(files.length, 1, world);
      assert.deepEqual(apply(readFileSync(join(dir, files[0].path), "utf8"), text.slice(text.indexOf("--- a/"))), lines(files[0].text), world);
    }
    console.log(`${found} of ${worlds.length} worlds have an encounter a step runs that places something`);
    assert.ok(found > 60, String(found));
  });

  it("adds, moves and removes a placement inside an encounter, as a patch git applies", () => {
    const dir = join(SCRIPTS, "strike_vampire");
    const info = readWorld(dir, "strike_vampire");
    let draft = takeApart(info, "tt");
    const t = threads(info, draft).find((x) => x.block === "sc_bay");
    assert.ok(t, "the bay's encounter");
    const [first, second] = t.places.flatMap((p, i) => (p.length ? [i] : []));
    const known = placeable(info.units.get(t.unit));
    const name = t.places[first][0];
    let next = removePlacement(t.lines, first, name);
    next = addPlacement(next, second, name, {}, [], t.places[second]); // into the next fight's list
    next = addPlacement(next, second, "sq_tank", {}, [], t.places[second]); // one more group
    draft = setBlock(draft, t.unit, t.block, next);
    const after = placements(info.units.get(t.unit), next);
    assert.ok(known.has("sq_tank") && after[second].includes(name) && after[second].includes("sq_tank") && !after[first].includes(name));
    const text = patch(draft, dir);
    assert.match(text, /now also places sq_tank/);
    assert.doesNotThrow(() => execFileSync("git", ["apply", "--check", "-"], { cwd: join(SCRIPTS, "../../.."), input: text, stdio: ["pipe", "pipe", "pipe"] }));
    // back as it was: no difference
    assert.equal(patch(setBlock(draft, t.unit, t.block, linesOfBlock(info.units.get(t.unit), t.block)), dir), "");
    assert.throws(() => changedFiles(setBlock(draft, t.unit, t.block, ["script other():"]), dir), /encounter lines/);
    assert.throws(() => changedFiles(setBlock(draft, t.unit, "nothing", []), dir), /not a draft: encounter/);
  });

  it("adds, removes and moves in every block that places something, changing nothing else", async (t) => {
    let api;
    try {
      ({ api } = await loadBullshcript());
    } catch {
      return t.skip("no BullShcript");
    }
    const errors = (text) => api.compileScriptFiles([api.parseScriptFile("es/block.es", text)]).diagnostics.filter((d) => d.severity === "error").length;
    const count = { worlds: 0, blocks: 0, add: 0, remove: 0, move: 0, "refused add": 0, "refused remove": 0, "refused move": 0 };
    for (const world of readdirSync(SCRIPTS).filter((w) => existsSync(join(SCRIPTS, w, "es")))) {
      const info = readWorld(join(SCRIPTS, world), world);
      let mine = 0;
      for (const [unitName, unit] of info.units) {
        const file = unit.text.split(/\r?\n/);
        const known = placeable(unit);
        const arrays = [...known].filter(([, x]) => x.array).map(([n]) => n);
        const how = (name) => {
          const x = known.get(name.replace(/\[.*$/, ""));
          return { array: x.array && !name.includes("["), verb: x.kind === "object" ? "create" : "place" };
        };
        // one of each sort the unit declares
        const sorts = [...new Map([...known].map(([n, x]) => [`${x.kind} ${x.array}`, n])).values()];
        for (const block of unit.blocks.keys()) {
          const lines = linesOfBlock(unit, block);
          const places = placements(unit, lines);
          if (!places.some((p) => p.length)) continue;
          mine++;
          count.blocks++;
          const header = file[blockRange(file, block).start - 1];
          const before = errors([header, ...lines].join("\n"));
          const names = places.flat();
          // `next` compiles as the block did, places `want`, and differs from the block in `changed` lines at most
          const check = (kind, next, want, changed, where) => {
            count[kind]++;
            assert.equal(errors([header, ...next].join("\n")), before, `compiles: ${where}\n${next.join("\n")}`);
            assert.deepEqual(placements(unit, next).flat().sort(), want.sort(), where);
            let head = 0;
            while (head < lines.length && lines[head] === next[head]) head++;
            let tail = 0;
            while (tail < lines.length - head && tail < next.length - head && lines.at(-1 - tail) === next.at(-1 - tail)) tail++;
            assert.ok(Math.max(lines.length, next.length) - head - tail <= changed, `nothing else: ${where}`);
          };
          const attempt = (kind, fn) => {
            try {
              return fn();
            } catch (error) {
              assert.match(error.message, /also places|already places sets/);
              count[`refused ${kind}`]++;
              return undefined;
            }
          };
          const less = (name) => names.toSpliced(names.indexOf(name), 1);
          lines.forEach((line, i) => {
            if (/^\s*(#|$)/.test(line)) return;
            const where = `${world} ${unitName} ${block} line ${i}: ${line.trim()}`;
            for (const name of sorts) {
              const next = attempt("add", () => addPlacement(lines, i, name, how(name), arrays, places[i]));
              if (next) check("add", next, [...names, name], 1, `add ${name}, ${where}`);
            }
            for (const name of places[i]) {
              const gone = attempt("remove", () => removePlacement(lines, i, name, places[i]));
              if (!gone) continue;
              check("remove", gone, less(name), 1, `remove ${name}, ${where}`);
              const j = places.findIndex((p, k) => k !== i && p.length);
              const to = j < 0 ? lines.findIndex((l, k) => k !== i && !/^\s*(#|$)/.test(l)) : j;
              if (to < 0) continue;
              const moved = attempt("move", () => movePlacement(lines, i, name, to, places, how(name), arrays));
              if (moved) check("move", moved, [...names], Math.abs(to - i) + 2, `move ${name}, ${where}`);
            }
          });
        }
      }
      if (mine) count.worlds++;
    }
    console.log(Object.entries(count).map(([k, v]) => `${k} ${v}`).join(", "));
    assert.ok(count.worlds > 60 && count.add > 5000 && count.remove > 1000 && count.move > 1000, JSON.stringify(count));
    return undefined;
  });

  it("keeps a block with a statement, and counts only problems the change brought", () => {
    assert.deepEqual(removePlacement(["    if x:", "        a.place()", "    b()"], 1, "a"), ["    if x:", "        pass", "    b()"]);
    assert.deepEqual(removePlacement(["    a.place()", "    b()"], 0, "a"), ["    b()"]);
    assert.deepEqual(addPlacement(["    fight([], [y])"], 0, "a", {}, ["y"], ["y"]), ["    fight([a], [y])"]);
    assert.deepEqual(addPlacement(["    sleep(1)"], 0, "a"), ["    sleep(1)", "    a.place()"]);
    // a list the line does not place from, and an index, are left alone
    assert.deepEqual(addPlacement(["    sleep_until(dead([y]))"], 0, "a"), ["    sleep_until(dead([y]))", "    a.place()"]);
    assert.deepEqual(addPlacement(["    y[0].place()"], 0, "a", {}, ["y"], ["y[0]"]), ["    y[0].place()", "    a.place()"]);
    assert.throws(() => removePlacement(["    hive(a, b)"], 0, "a", ["a", "b"]), /also places b/);
    const stuck = (s) => ({ kind: "stuck", step: "p", text: `nothing moved for ${s} s` });
    assert.deepEqual(newProblems([stuck(30)], [stuck(45), { kind: "never", text: "sq_2 is only asked about" }]).map((p) => p.kind), ["never"]);
  });

  it("moves an item between steps of its phase only, and undoes what is still the last change", () => {
    const data = mkdtempSync(join(tmpdir(), "sbedit-"));
    try {
      const dir = join(SCRIPTS, "strike_vampire");
      let draft = takeApart(readWorld(dir, "strike_vampire"), "tt");
      const [first, other] = [draft.phases[0], draft.phases[1]];
      const item = first.steps[0].items[0];
      draft = addStep(draft, first.steps[0].id);
      const added = draft.phases[0].steps[1].id;
      saveDraft(data, draft);
      assert.throws(() => undoDraft(data, "tt"), /nothing to undo/);
      assert.throws(() => editDraft(data, "tt", (d) => moveItemTo(d, item.id, other.steps[0].id)), /stays in its phase/);
      editDraft(data, "tt", (d) => moveItemTo(d, item.id, added));
      assert.equal(loadDraft(data, "tt").phases[0].steps[1].items[0].code, item.code);
      assert.match(patch(loadDraft(data, "tt"), dir), /# \w+: moved |\n-    /);
      undoDraft(data, "tt");
      assert.deepEqual(loadDraft(data, "tt"), draft);
      editDraft(data, "tt", (d) => removeItem(d, item.id));
      saveDraft(data, addItem(loadDraft(data, "tt"), added, { code: "sleep(1)" }));
      assert.throws(() => undoDraft(data, "tt"), /changed in the page/);
      assert.ok(outline(loadDraft(data, "tt")).some((l) => l.includes("Wait 1 seconds")));
    } finally {
      rmSync(data, { recursive: true, force: true });
    }
  });

  it("works from the command line", () => {
    const data = mkdtempSync(join(tmpdir(), "sbedit-"));
    try {
      const run = (...args) => execFileSync(process.execPath, [CLI, ...args, "--draft", "cc"], { env: { ...process.env, D1_SANDBOX_DATA: data }, encoding: "utf8", stdio: ["ignore", "pipe", "pipe"] });
      run("take", "--world", "strike_vampire");
      assert.throws(() => run("take", "--world", "strike_vampire"), /already a draft/);
      const [, id, code] = /^ {2}(i\d+) {2}(\w+)/m.exec(run("steps"));
      assert.ok(id && code);
      assert.equal(run("diff"), "");
      run("remove", "--item", id);
      assert.match(run("diff"), /^# strike_vampire, draft cc\./);
      assert.ok(existsSync(join(data, "drafts", "cc", "build", "es")));
      run("undo");
      assert.equal(run("diff"), "");
      assert.throws(() => run("add", "--step", "s1", "--place", "no_such_group"), /has no squad named/);
    } finally {
      rmSync(data, { recursive: true, force: true });
    }
  });
});
