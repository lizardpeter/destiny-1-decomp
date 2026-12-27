// SPDX-License-Identifier: GPL-2.0-or-later
// The test run of a built creation (build.mjs) in a process of its own: rehearsal.mjs with the project's script host.
// Prints one JSON line after the other: { progress } and at the end { result }.
import { readFileSync } from "node:fs";
import { join } from "node:path";
import { pathToFileURL } from "node:url";
import { APP } from "./project.mjs";
import { rehearse } from "./rehearsal.mjs";

const dir = process.argv[2], json = name => JSON.parse(readFileSync(join(dir, name), "utf8")), say = m => process.stdout.write(JSON.stringify(m) + "\n");
const creation = json("creation.json"), plan = json("plan.json"), build = json("build.json");
const { Sidecar } = await import(pathToFileURL(join(APP, "tools", "script-host", "src", "sidecar.mjs")).href);
// The settings the project's full game gives its script host, as far as they matter here.
const env = { ...process.env, D1_SCRIPTS_DIR_FOR: `${build.world}=${build.scripts}`, D1_BUNDLES_DIR: join(dir, "bundles"), D1_SCRIPTS_EARLY_TRIGGERS: "1", D1_SCRIPTS_KILLS_FROM_ALIVE: "1", D1_AH_SCRIPTS_PROGRESS: "1",
    D1_AH_SCRIPTS_MEMBER_STATES: "1", D1_AH_SCRIPTS_NAMED_SQUADS: "1", D1_AH_SCRIPTS_SQUAD_COUNTS: "1" };
delete env.D1_SCRIPTS_DIR;
const first = creation.things.find(t => t.type === "start" && !t.checkpoint) ?? creation.things[0];
const result = await rehearse({ Sidecar, env, plan, creation, start: first?.position ?? [0, 0, 0], world: build.world, progress: (seconds, step) => say({ progress: { seconds: Math.round(seconds), step } }) });
say({ result });
process.exit(0);
