#!/usr/bin/env node
// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The player's own package data for the sandbox's map and level, with no Oodle library: Blam Network's MIT poodle
// decodes the blocks and gibbon reads the packages (the tiger checkout export-bundles.mjs uses; nothing is copied here).
//
//   node unpack.mjs <packages> <folder>   tags as hex, one per line, on stdin -> <folder>/<TAG>_tag.bin
//   node unpack.mjs --blocks              stdin: u32 length + stored block ... stdout: u32 length + plain (0: bad)
import { createRequire } from "node:module";
import { mkdirSync, readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { loadGibbon, openSet, tigerDir } from "../../ps4_setup/d1-worlds.mjs";

const [first, folder] = process.argv.slice(2);
if (first === "--blocks") {
  const { decompress } = createRequire(import.meta.url)(path.resolve(tigerDir(), "packages/poodle/dist-cjs/decompress.js"));
  let pending = [];
  let held = 0;
  let want = 4; // bytes the next step needs, so that a block arriving in pieces is joined once
  process.stdin.on("data", (chunk) => {
    pending.push(chunk);
    held += chunk.length;
    if (held < want) return;
    let data = Buffer.concat(pending);
    for (;;) {
      want = data.length >= 4 ? 4 + data.readUInt32LE(0) : 4;
      if (data.length < 4 || data.length < want) break;
      let plain;
      try {
        plain = decompress(data.subarray(4, want), 0x40000);
      } catch (error) {
        process.stderr.write(`unpack: ${error.message}\n`);
        plain = new Uint8Array(0);
      }
      const size = Buffer.alloc(4);
      size.writeUInt32LE(plain.length);
      process.stdout.write(size);
      process.stdout.write(plain);
      data = data.subarray(want);
    }
    pending = [data];
    held = data.length;
  });
} else if (first && folder) {
  const set = openSet(loadGibbon(), first);
  mkdirSync(folder, { recursive: true });
  for (const word of readFileSync(0, "utf8").split(/\s+/).filter(Boolean)) {
    const tag = Number.parseInt(word, 16) >>> 0;
    const data = set.try_read_tag(tag);
    if (data) writeFileSync(path.join(folder, `${tag.toString(16).toUpperCase().padStart(8, "0")}_tag.bin`), data);
  }
} else {
  process.stderr.write("usage: unpack.mjs <packages> <folder> | --blocks\n");
  process.exit(2);
}
