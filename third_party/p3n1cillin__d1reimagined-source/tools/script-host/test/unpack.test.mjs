// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// unpack.mjs --blocks, the decoding process d1-world-geometry talks to. Skips without a built tiger checkout.
import assert from "node:assert/strict";
import { spawnSync } from "node:child_process";
import { existsSync } from "node:fs";
import { join } from "node:path";
import { describe, it } from "node:test";
import { fileURLToPath } from "node:url";
import { tigerDir } from "../../ps4_setup/d1-worlds.mjs";

const tiger = tigerDir();
const skip = tiger && existsSync(join(tiger, "packages/poodle/dist-cjs/decompress.js")) ? false : "no built tiger checkout (set D1_TIGER_DIR)";
const UNPACK = fileURLToPath(new URL("../tools/unpack.mjs", import.meta.url));

describe("unpack.mjs --blocks", { skip }, () => {
  it("answers every block, a broken one with length 0", () => {
    const block = (bytes) => {
      const size = Buffer.alloc(4);
      size.writeUInt32LE(bytes.length);
      return Buffer.concat([size, Buffer.from(bytes)]);
    };
    const r = spawnSync(process.execPath, [UNPACK, "--blocks"], { input: Buffer.concat([block([1, 2, 3]), block(new Uint8Array(1 << 17))]) });
    assert.equal(r.status, 0, String(r.stderr));
    assert.deepEqual([...r.stdout], [0, 0, 0, 0, 0, 0, 0, 0]);
  });
});
