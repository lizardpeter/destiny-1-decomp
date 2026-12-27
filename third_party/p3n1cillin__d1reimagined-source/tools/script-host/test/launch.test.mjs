// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's start of the sandbox: finding the copy, setup that resumes and notices a changed copy. Made-up files.
import assert from "node:assert/strict";
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { delimiter, join } from "node:path";
import { after, describe, it } from "node:test";
import { openSet } from "../../ps4_setup/d1-worlds.mjs";
import { packageDirs, setUp } from "../tools/launch.mjs";

describe("setup from the launcher", () => {
  const root = mkdtempSync(join(tmpdir(), "d1-launch-"));
  after(() => rmSync(root, { recursive: true, force: true }));
  const game = join(root, "CUSA00219");
  const data = join(root, "data");
  const pkg = (dir, name, text = "x") => {
    mkdirSync(join(dir, "packages"), { recursive: true });
    writeFileSync(join(dir, "packages", name), text);
  };
  const runs = [];
  const exportRows = (fails) => async (packages, out) => {
    runs.push(packages);
    mkdirSync(out, { recursive: true });
    if (fails) throw new Error("cut off");
    writeFileSync(join(out, "index.json"), "{}");
  };
  const start = (options = {}) => setUp({ game, data, say: () => {}, exportRows: exportRows(false), free: () => 1e10, ...options });

  it("says what is wrong with the copy or the disk, in a sentence", async () => {
    await assert.rejects(start({ game: undefined }), /not set up yet. Press Setup/);
    await assert.rejects(start(), /incomplete/);
    pkg(game, "a_0001_0.pkg");
    await assert.rejects(start({ free: () => 1 }), /not enough free disk space/);
    assert.equal(runs.length, 0);
  });

  it("starts again after a cut off run, runs once, and again when the copy changes; drafts stay", async () => {
    await assert.rejects(start({ exportRows: exportRows(true) }), /cut off/);
    const got = await start();
    assert.ok(existsSync(join(got.bundles, "index.json")));
    await start();
    assert.equal(runs.length, 2);
    mkdirSync(join(data, "maps"));
    mkdirSync(join(data, "drafts"));
    pkg(`${game}-UPDATE`, "a_0001_1.pkg");
    assert.equal((await start()).packages, [join(game, "packages"), join(`${game}-UPDATE`, "packages")].join(delimiter));
    assert.equal(runs.length, 3);
    assert.equal(existsSync(join(data, "maps")), false);
    assert.ok(existsSync(join(data, "drafts")));
    assert.equal(packageDirs(`${game}/`).length, 2);
  });

  it("reads the rows again when a release reads them in another way; maps stay", async () => {
    mkdirSync(join(data, "maps"));
    await start({ reader: "newer" });
    await start({ reader: "newer" });
    assert.equal(runs.length, 4);
    assert.ok(existsSync(join(data, "maps")));
  });

  it("two first reads at the same moment: the first complete one stays, the other is dropped; only a dead read's folder is cleaned up", async () => {
    const both = join(root, "both");
    const dead = "bundles.part-99999999";
    for (const name of ["bundles.part", dead, `bundles.part-${process.ppid}`]) mkdirSync(join(both, name), { recursive: true });
    const first = async (packages, out) => {
      // The other program, with a folder of its own, finishes while this one still reads.
      mkdirSync(join(both, "bundles"));
      writeFileSync(join(both, "bundles", "index.json"), "other");
      writeFileSync(join(both, "bundles", "setup.json"), stamp);
      await exportRows(false)(packages, out);
    };
    const stamp = readFileSync(join((await start({ reader: "newer" })).bundles, "setup.json"), "utf8");
    const got = await start({ data: both, reader: "newer", exportRows: first });
    assert.equal(readFileSync(join(got.bundles, "index.json"), "utf8"), "other");
    assert.deepEqual(readdirSync(both).sort(), ["bundles", `bundles.part-${process.ppid}`]);
    // Cut off before the swap: nothing half read is taken for complete.
    const cut = join(root, "cut");
    await assert.rejects(start({ data: cut, exportRows: exportRows(true) }), /cut off/);
    assert.deepEqual(readdirSync(cut), []);
  });

  it("a split dump reads each package's newest patch", () => {
    const sets = { base: new Map([[1, { patch: 0 }], [2, { patch: 0 }]]), update: new Map([[1, { patch: 3 }]]) };
    const g = { c_package_set: { open_directory: (dir, options) => ({ paths: new Map(sets[dir]), dir, options }) } };
    const set = openSet(g, ["base", "update"].join(delimiter));
    assert.deepEqual([...set.paths].map(([id, f]) => [id, f.patch]).sort(), [[1, 3], [2, 0]]);
    assert.equal(set.options.base_dir, "base");
  });
});
