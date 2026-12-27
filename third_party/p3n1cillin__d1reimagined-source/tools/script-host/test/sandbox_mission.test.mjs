// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox's drafts: the operations, compiling, export, and (with a BullShcript checkout) runs of a
// compiled draft. No game data: without D1_BUNDLES_DIR the rows are stand-ins.

import assert from "node:assert/strict";
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { after, test } from "node:test";
import { fileURLToPath } from "node:url";
import { addItem, addStep, allSteps, join as joinSteps, movePhase, split, toggle } from "../sandbox/draft_ops.js";
import { findBullshcript } from "../src/bullshcript.mjs";
import { compile, exportMod, listDrafts, loadDraft, readWorld, saveDraft, takeApart, warnings } from "../src/sandbox_mission.mjs";
import { createSandboxServer, dataDir, headless } from "../tools/sandbox.mjs";

const tmp = mkdtempSync(join(tmpdir(), "d1-sandbox-"));
after(() => rmSync(tmp, { recursive: true, force: true }));

// A two-phase world of our own.
const WORLD = join(tmp, "world");
const put = (path, text) => {
  mkdirSync(join(WORLD, path, ".."), { recursive: true });
  writeFileSync(join(WORLD, path), text);
};
put("es/w/w.es", '@activity("w")\n@start_slice("r1", "one")\n@phase("one", "r1")\n@phase("two", "r2")\n\nw_one one\nw_two two\n');
put("es/w/w/w_one.esp", "player_trigger pt_a\nsquad sq_a\n\nscript main():\n    # first\n    pt_a.reset()\n    sleep_until(pt_a.is_triggered())\n    sq_a.place()\n");
put("es/w/w/w_two.esp", "script main():\n    set_activity_complete()\n");

const read = (dir, path) => readFileSync(join(dir, path), "utf8");

test("a mission taken apart and not changed is the original, byte for byte", () => {
  const info = readWorld(WORLD, "w");
  const draft = takeApart(info, "same");
  assert.equal(draft.phases[0].steps[0].items.length, 3);
  const out = join(tmp, "same");
  assert.deepEqual(compile(draft, WORLD, out).changed, []);
  for (const path of ["es/w/w.es", "es/w/w/w_one.esp", "es/w/w/w_two.esp"]) assert.equal(read(out, path), read(WORLD, path));
});

test("split, join, switch off and reorder", () => {
  const draft = takeApart(readWorld(WORLD, "w"), "cut");
  const cut = split(draft, "s1", 2);
  assert.deepEqual(allSteps(cut).map((s) => s.step.items.length), [2, 1, 1]);
  assert.deepEqual(joinSteps(cut, "s1").phases, draft.phases);
  assert.throws(() => joinSteps(draft, "s1"), /phases cannot be joined/);
  const out = join(tmp, "cut");
  assert.deepEqual(compile(cut, WORLD, out).changed, ["one"]);
  assert.match(read(out, "es/w/w/w_one.esp"), /print\("draft-step s1"\)[\s\S]*print\("draft-step s\d+"\)\n    sq_a\.place\(\)/);
  const off = toggle(draft, "s1");
  compile(off, WORLD, out);
  assert.match(read(out, "es/w/w.es"), /@start_slice\("r2", "two"\)/);
  assert.doesNotMatch(read(out, "es/w/w.es"), /w_one one/);
  compile(movePhase(draft, "two", -1), WORLD, out);
  assert.match(read(out, "es/w/w.es"), /@phase\("two", "r2"\)\n@phase\("one", "r1"\)/);
});

test("a template step declares what it names, and unfinished items are warned about", () => {
  const info = readWorld(WORLD, "w");
  const added = addStep(takeApart(info, "add"), "s1", "scan");
  const step = added.phases[0].steps[1];
  assert.ok(warnings(added, info).some((w) => w.step === step.id && /pick what/.test(w.text)));
  const named = addItem(added, step.id, { wait: { mode: "all", conds: [{ type: "use", row: "o_console" }] } }, 0);
  const out = join(tmp, "add");
  compile(named, WORLD, out);
  const text = read(out, "es/w/w/w_one.esp");
  assert.match(text, /object o_console\ninteractable o_console_use/);
  assert.match(text, /o_console_use\.import_only_bind\(o_console\)/);
});

test("drafts and mods on disk, and names are checked", () => {
  const data = join(tmp, "data");
  const draft = takeApart(readWorld(WORLD, "w"), "my-edit");
  saveDraft(data, draft);
  assert.deepEqual(loadDraft(data, "my-edit"), draft);
  assert.deepEqual(listDrafts(data), [{ name: "my-edit", world: "w", title: "my-edit" }]);
  assert.throws(() => saveDraft(data, { ...draft, name: "../out" }), /a name is/);
  const dir = exportMod(draft, WORLD, join(tmp, "mods"));
  assert.deepEqual(JSON.parse(read(dir, "mod.json")).missions, [{ world: "w", title: "my-edit" }]);
  assert.equal(read(dir, "missions/w/es/w/w/w_one.esp"), read(WORLD, "es/w/w/w_one.esp"));
  exportMod(draft, WORLD, join(tmp, "mods"));
  writeFileSync(join(dir, "main.js"), "mod.log('mine')");
  assert.throws(() => exportMod(draft, WORLD, join(tmp, "mods")), /another mod/);
  saveDraft(join(tmp, "got"), { ...draft, name: "friend" });
  const got = join(tmp, "got/drafts/friend/draft.json");
  writeFileSync(got, readFileSync(got, "utf8").replace('"friend"', '"my-edit"'));
  assert.equal(loadDraft(join(tmp, "got"), "friend").name, "friend");
  assert.throws(() => compile({ ...draft, phases: [{ phase: "nine", steps: [] }] }, WORLD, join(tmp, "bad")), /not a draft/);
});

test("the data folder is the user's own on every system", () => {
  assert.match(dataDir({ LOCALAPPDATA: "C:/a" }, "win32").replaceAll("\\", "/"), /C:\/a\/ProjectTiger\/sandbox$/);
  assert.match(dataDir({}, "linux").replaceAll("\\", "/"), /\.local\/share\/ProjectTiger\/sandbox$/);
  assert.match(dataDir({}, "darwin").replaceAll("\\", "/"), /Library\/Application Support\/ProjectTiger\/sandbox$/);
});

test("the server starts with no game data and serves its own files only", async () => {
  const server = createSandboxServer({ maps: join(tmp, "none"), data: join(tmp, "data") });
  await new Promise((done) => server.listen(0, "127.0.0.1", done));
  try {
    const get = (path) => fetch(`http://127.0.0.1:${server.address().port}${path}`);
    for (const path of ["/", "/main.js", "/view3d.js", "/vendor/three/build/three.core.js", "/api/setup", "/api/drafts"]) {
      assert.equal((await get(path)).status, 200, path);
    }
    assert.ok((await (await get("/api/worlds")).json()).some((w) => w.world === "strike_starfish"));
    assert.equal((await get("/..%2fpackage.json")).status, 404);
    assert.equal((await get("/vendor/three/LICENSE")).status, 404);
    assert.equal((await get("/api/geo")).status, 204);
  } finally {
    server.close();
  }
});

const noRuntime = findBullshcript() ? false : "no built BullShcript checkout";
const STARFISH = fileURLToPath(new URL("../../../ps4/scripts/56578/strike_starfish", import.meta.url));
const run = (scripts) => headless({ world: "strike_starfish", maps: join(tmp, "none"), scripts, limit: 1200 });

test("a mission runs headless, and its draft runs the same: unchanged, split, added to, and as an exported mod", { skip: noRuntime }, async () => {
  const info = readWorld(STARFISH, "strike_starfish");
  const draft = takeApart(info, "star");
  const original = await run();
  assert.equal(original.summary.outcome, "complete");
  const built = (changed, name) => {
    compile(changed, STARFISH, join(tmp, name));
    return run(join(tmp, name));
  };
  const same = await built(draft, "u");
  assert.deepEqual({ ...same.summary }, { ...original.summary });
  assert.deepEqual(same.findings, original.findings);
  const second = draft.phases[1].steps[0];
  const parts = split(draft, second.id, 2);
  assert.equal((await built(parts, "p")).summary.outcome, "complete");
  let more = addStep(draft, second.id, "empty");
  const added = more.phases[1].steps[1].id;
  more = addItem(more, added, { wait: { mode: "all", conds: [{ type: "reach", row: "pt_wake_trash01" }] } });
  more = addItem(more, added, { do: { verb: "place", row: "sq_trash01_hive01" } });
  assert.equal((await built(more, "a")).summary.outcome, "complete");
  const mod = exportMod(more, STARFISH, join(tmp, "mods"), "star-mod");
  assert.equal((await run(join(mod, "missions/strike_starfish"))).summary.outcome, "complete");
});
