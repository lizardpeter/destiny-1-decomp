// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The mission sandbox's live view (tools/sandbox.mjs --state DIR [--control FILE]): reads the state files the sidecar
// writes (live_state.mjs) and turns the page's buttons into the activity host's `sandbox` control lines.

import { appendFileSync, readdirSync, readFileSync, statSync } from "node:fs";
import { join } from "node:path";
import { MAX_COUNT } from "./sandbox.mjs";

export const STALE = 5000; // ms
const WORD = /^[\w.[\]]+$/;

const LISTED = 60_000; // ms: a file not touched for longer is of a mission that stopped

// The state file asked for (`id`, its name; else the newest), with its age in ms and the missions running beside it;
// undefined when there is none that reads.
export function readLive(dir, id, now = Date.now()) {
  let files = [];
  try {
    files = readdirSync(dir).filter((f) => f.endsWith(".json"))
      .map((f) => ({ id: f, path: join(dir, f), at: statSync(join(dir, f)).mtimeMs }))
      .sort((a, b) => b.at - a.at);
  } catch {
    return undefined;
  }
  const found = [];
  for (const file of files) {
    try {
      const state = JSON.parse(readFileSync(file.path, "utf8"));
      if (state.v === 1 && typeof state.world === "string") found.push({ id: file.id, age: Math.max(0, Math.round(now - file.at)), state });
    } catch {
      // not ours, or half gone
    }
  }
  const chosen = id ? found.find((f) => f.id === id) : found[0];
  if (!chosen) return undefined;
  return { ...chosen, instances: found.filter((f) => f === chosen || f.age <= LISTED).map((f) => ({ id: f.id, world: f.state.world, age: f.age })) };
}

// One button as a control line. `nameOf(key)` is the row's script name. Throws rather than write anything odd.
export function controlLine({ do: verb, key, count, index }, nameOf) {
  const name = () => {
    const found = nameOf(String(key));
    // The words go into a line of the host's control file: nothing with blanks or line ends.
    if (!found || !WORD.test(found) || found.startsWith("0x")) throw new Error(`${verb} wants a row whose script name is known`);
    return found;
  };
  if (verb === "phase") {
    if (!Number.isInteger(index) || index < 0 || index > 999) throw new Error("phase wants an index");
    return `sandbox phase ${index}`;
  }
  if (verb === "place") {
    if (count === undefined || count === null) return `sandbox place ${name()}`;
    if (!Number.isInteger(count) || count < 1 || count > MAX_COUNT) throw new Error("place wants a count of 1 or more");
    return `sandbox place ${name()} ${count}`;
  }
  if (verb === "clear") return `sandbox clear ${key === "all" ? "all" : name()}`;
  if (verb === "kill" || verb === "trigger") return `sandbox ${verb} ${name()}`;
  throw new Error("a live game takes place, kill, clear, trigger and phase");
}

// The host takes the file whole by renaming it, so lines are only ever added.
export const writeControl = (path, line) => appendFileSync(path, `${line}\n`);
