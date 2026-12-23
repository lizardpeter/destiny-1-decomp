// SPDX-License-Identifier: GPL-2.0-or-later
// d1-activity-host's script sidecar without BullShcript: tools/script-host/PROTOCOL.md v1, answered by this folder's
// Python runner (d1script, sidecar.py) with the host's stdin and stdout passed straight through.
//
//   D1_AH_SCRIPTS_SIDECAR=node ${REPO}/lab/script-runner/sidecar.mjs
//
// Scripts: folders of your own in D1_SCRIPTHOST_DIRS (a file there replaces the project's file of the same path), then
// the project's own (D1_SCRIPTS_DIR, default ps4/scripts/56578). Content exports: D1_BUNDLES_DIR (game data, private).
// The runner's own settings (D1S_*) are listed in README.md; the ones strikes need are on unless set to 0.
import { spawn } from "node:child_process";
import { existsSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, "..", "..");
const env = { ...process.env };
if (!env.D1_SCRIPTS_DIR) env.D1_SCRIPTS_DIR = join(repo, "ps4", "scripts", "56578");
if (!env.D1S_WITH_BASE) env.D1S_WITH_BASE = "1";
for (const k of ["D1S_DELETE_NEW_INCARNATION", "D1S_OBJECTIVE_PROGRESS", "D1S_SEQUENCE_CONTENT", "D1S_SQUAD_STATE",
                 "D1S_ROSTER_NAMED", "D1S_DEFAULT_ORDERS"]) {
    if (!env[k]) env[k] = "1";
}
// LAB ONLY: lab.json beside this file ({"KNOB": "value"}) goes into the runner's environment. No file: nothing extra.
const lab = join(here, "lab.json");
if (existsSync(lab)) {
    const extra = JSON.parse(readFileSync(lab, "utf8"));
    for (const [k, v] of Object.entries(extra)) env[k] = String(v);
    process.stderr.write(`d1script sidecar: LAB settings from lab.json: ${Object.keys(extra).join(", ")}\n`);
}
const [cmd, args] = process.platform === "win32" ? ["py", ["-3"]] : ["python3", []];
const child = spawn(cmd, [...args, join(here, "sidecar.py")], { env, stdio: "inherit" });
child.on("exit", (code, signal) => process.exit(code ?? (signal ? 1 : 0)));
child.on("error", (e) => {
    process.stderr.write(`d1script sidecar: cannot start ${cmd}: ${e.message}\n`);
    process.exit(1);
});
