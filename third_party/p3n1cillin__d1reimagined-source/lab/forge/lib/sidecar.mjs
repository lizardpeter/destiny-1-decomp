// SPDX-License-Identifier: GPL-2.0-or-later
// What the activity host starts instead of the project's script host while a creation runs: the script host itself, with
// Forge's relay in front of it. JSON lines from the host on stdin, answers on stdout. FORGE_PLAY names the built creation
// (build.mjs), FORGE_SESSION the folder of this session: what happens is written to journal.jsonl there, and lines added
// to control.txt there are commands.
import { appendFileSync, readFileSync } from "node:fs";
import { join } from "node:path";
import { createInterface } from "node:readline";
import { pathToFileURL } from "node:url";
import { APP } from "./project.mjs";
import { Relay } from "./relay.mjs";
import { follow, player } from "./follow.mjs";

const { FORGE_PLAY: play, FORGE_SESSION: session } = process.env;
const { Sidecar } = await import(pathToFileURL(join(APP, "tools", "script-host", "src", "sidecar.mjs")).href);
const plan = JSON.parse(readFileSync(join(play, "plan.json"), "utf8"));

let writable = true;
const tell = e => { if (writable) try { appendFileSync(join(session, "journal.jsonl"), JSON.stringify({ at: Date.now(), ...e }) + "\n"); } catch { writable = false; process.stderr.write("Forge cannot write its journal.\n"); } };

const where = player(join(session, "playtrace.txt")), orders = follow(join(session, "control.txt"));
let last;

const relay = new Relay({ Sidecar, env: process.env, plan, tell, player: () => { const p = where(); if (p) last = p; return p; }, write: m => process.stdout.write(JSON.stringify(m) + "\n") });
relay.log = text => process.stderr.write(text + "\n");
tell({ type: "ready", id: plan.id });
let told = 0;
for await (const line of createInterface({ input: process.stdin, crlfDelay: Infinity })) {
    if (!await relay.line(line)) break;
    for (const o of orders()) if (o.trim() === "skip" && !relay.skip()) tell({ type: "note", text: "There is no step to skip right now." });
    // Now and then, for the editor: where the player stands.
    if (last && Date.now() - told > 500) { told = Date.now(); tell({ type: "where", position: last.position.map(v => Math.round(v * 100) / 100), yaw: Math.round(last.yaw) }); }
}
tell({ type: "closed" });
