#!/usr/bin/env node
// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The launcher's "Mission sandbox" button, the same on Windows, Linux and macOS:
//
//   node launch.mjs --game <folder of the player's game copy> [--update <folder>] [--parent <pid>] [--no-open | --prepare]
//
// Serves the sandbox on this computer only (port 8791, or a free one), opens the page in the default browser and
// sets it up from the player's own copy, which the page shows. A second start opens the running one. It ends with
// the launcher (--parent). --prepare only sets it up, for a This PC session (tools/ps4_setup/d1-this-pc-scripts.py): the
// last line on stdout is {bundles, tiger} or {error}. Everything it writes is in <user data>/ProjectTiger/sandbox, which holds game data: its log
// names steps and errors only.
import { execFile, spawn } from "node:child_process";
import { createHash } from "node:crypto";
import { appendFileSync, existsSync, mkdirSync, readdirSync, readFileSync, renameSync, rmSync, statfsSync, statSync, writeFileSync } from "node:fs";
import { delimiter, join, resolve } from "node:path";
import { fileURLToPath } from "node:url";
import { tigerDir } from "../../ps4_setup/d1-worlds.mjs";
import { createSandboxServer, dataDir } from "./sandbox.mjs";

const REPO = resolve(fileURLToPath(new URL("../../..", import.meta.url)));
const NEEDED_BYTES = 2e9; // the rows, then each opened world's map, level and unpacked parts
const ROWS_BYTES = 2e8; // the rows alone

// The packages folders of a dump: the base's, then its update's when it is a folder of its own (`update`, else the
// one beside the base that the emulator would overlay).
export function packageDirs(game, update) {
  const root = game?.replace(/[\\/]+$/, "");
  if (!root) return [];
  return [root, ...(update ? [update] : [`${root}-UPDATE`, `${root}-patch`])].map((d) => join(d, "packages")).filter((d) => existsSync(d)).slice(0, 2);
}

// Changes when the copy does: the packages' names and sizes.
export function fingerprint(dirs) {
  const hash = createHash("sha256");
  for (const dir of dirs) {
    for (const name of readdirSync(dir).filter((n) => n.endsWith(".pkg")).sort()) hash.update(`${name} ${statSync(join(dir, name)).size}\n`);
  }
  return hash.digest("hex");
}

// Changes when a release reads the rows in another way.
const readerVersion = () => {
  const hash = createHash("sha256");
  for (const f of ["tools/script-host/tools/export-bundles.mjs", "tools/ps4_setup/d1-worlds.mjs"]) hash.update(readFileSync(join(REPO, f)));
  // The tiger libraries of the release, which do the reading.
  hash.update(/^TIGER_COMMIT = .*$/m.exec(readFileSync(join(REPO, "tools/release/pack_sandbox.py"), "utf8"))[0].trim());
  return hash.digest("hex");
};

const PART = /^bundles\.part(?:-(\d+)(?:-old)?)?$/;
const running = (pid) => {
  try {
    process.kill(pid, 0);
    return true;
  } catch (error) {
    return error.code === "EPERM";
  }
};

// Reads the rows of every world (seconds) into data/bundles, again when the copy or the reader changed or a run was cut off.
// The sandbox and a This PC session may do it at the same moment: each reads into its own folder, and the stamp is in that
// folder, so data/bundles is only ever a complete one.
export async function setUp({ game, update, data, say, exportRows, needed = NEEDED_BYTES, reader = readerVersion(), free = (dir) => { const s = statfsSync(dir); return s.bavail * s.bsize; } }) {
  const dirs = packageDirs(game, update);
  if (!game) throw new Error("Your copy of the game is not set up yet. Press Setup in the launcher, then try again.");
  if (!dirs.length || !readdirSync(dirs[0]).some((n) => n.endsWith(".pkg"))) {
    throw new Error("Your copy of the game is incomplete: it has no packages folder. Press Setup in the launcher.");
  }
  mkdirSync(data, { recursive: true });
  const bundles = join(data, "bundles");
  const want = fingerprint(dirs);
  const stamp = (dir) => {
    try {
      return JSON.parse(readFileSync(join(dir, "setup.json"), "utf8"));
    } catch {
      return undefined; // never set up
    }
  };
  const ready = () => {
    const have = stamp(bundles);
    return have?.copy === want && have.reader === reader && existsSync(join(bundles, "index.json"));
  };
  for (const name of readdirSync(data)) {
    const [part, pid] = PART.exec(name) ?? [];
    if (part && !(pid && running(Number(pid)))) rmSync(join(data, part), { recursive: true, force: true }); // left by a read that was cut off
  }
  if (!ready()) {
    if (free(data) < needed) throw new Error(`There is not enough free disk space in ${data}: it needs about ${needed / 1e6} MB.`);
    say("Reading your copy of the game…");
    const part = join(data, `bundles.part-${process.pid}`);
    try {
      await exportRows(dirs.join(delimiter), part);
      writeFileSync(join(part, "setup.json"), JSON.stringify({ copy: want, reader }));
      if (!ready()) {
        // Maps made from another copy go; the drafts stay. (0.1.39 and older kept the stamp beside the rows.)
        if ((stamp(bundles) ?? stamp(data))?.copy !== want) rmSync(join(data, "maps"), { recursive: true, force: true });
        rmSync(join(data, "setup.json"), { force: true });
        try {
          if (existsSync(bundles)) renameSync(bundles, `${part}-old`);
          renameSync(part, bundles);
        } catch (error) {
          if (!ready()) throw error; // else the other one was first
        }
      }
    } finally {
      for (const dir of [part, `${part}-old`]) rmSync(dir, { recursive: true, force: true });
    }
  }
  return { packages: dirs.join(delimiter), bundles };
}

const exportRows = (packages, out) => new Promise((done, failed) =>
  execFile(process.execPath, [join(REPO, "tools/script-host/tools/export-bundles.mjs"), packages, out], { maxBuffer: 1 << 24 },
    (error, _out, err) => (error ? failed(new Error("Your copy of the game could not be read. It may be incomplete.", { cause: err })) : done())));

function openBrowser(url) {
  // explorer.exe hands the address to the running shell, so the browser is not in the launcher's job and stays open.
  const [program, args] = process.platform === "win32" ? ["explorer.exe", [url]]
    : [process.platform === "darwin" ? "open" : "xdg-open", [url]];
  spawn(program, args, { stdio: "ignore", detached: true }).on("error", () => {}).unref();
}

async function main(argv) {
  const opt = (name) => (argv.includes(name) ? argv[argv.indexOf(name) + 1] : undefined);
  const data = dataDir();
  mkdirSync(data, { recursive: true });
  if (argv.includes("--prepare")) {
    const say = () => console.error("Mission scripts: reading your copy of the game (only the first time, up to a few minutes)...");
    try {
      const { bundles } = await setUp({ game: opt("--game"), update: opt("--update"), data, exportRows, say, needed: ROWS_BYTES });
      console.log(JSON.stringify({ bundles, tiger: tigerDir() ?? "" }));
    } catch (error) {
      if (error.cause) console.error(String(error.cause).trim().slice(-800));
      console.log(JSON.stringify({ error: error.message }));
      process.exitCode = 1;
    }
    return;
  }
  const show = argv.includes("--no-open") ? () => {} : openBrowser;
  const running = join(data, "running.json");
  try {
    const { url } = JSON.parse(readFileSync(running, "utf8"));
    const answer = await fetch(`${url}api/setup`, { signal: AbortSignal.timeout(2000) });
    if (answer.ok && (await answer.json()).launcher) return show(url);
  } catch {
    // none running
  }

  const log = (text) => appendFileSync(join(data, "sandbox.log"), `${new Date().toISOString()} ${text}\n`);
  // What a release folder carries: its own Python (Windows) and server programs.
  const python = join(REPO, "bin/python/python.exe");
  if (existsSync(python)) process.env.D1_PYTHON ??= python;
  const servers = join(REPO, { win32: "bin/servers", darwin: "bin/macos/servers" }[process.platform] ?? "bin/linux/servers");
  if (existsSync(servers)) process.env.D1_SERVER_BIN ??= servers;
  process.env.D1_SANDBOX_DATA ??= data;

  const state = { state: "working", line: "Starting…" };
  const run = async () => {
    Object.assign(state, { state: "working", line: "Starting…" });
    try {
      const got = await setUp({ game: opt("--game"), update: opt("--update"), data, exportRows, say: (line) => Object.assign(state, { line }) });
      process.env.D1_NAV_PACKAGES = got.packages;
      process.env.D1_BUNDLES_DIR = got.bundles;
      Object.assign(state, { state: "ready", line: "" });
      log("ready");
    } catch (error) {
      Object.assign(state, { state: "failed", line: error.message });
      log(`setup failed: ${error.message} ${String(error.cause ?? "").trim().slice(-800)}`);
    }
  };
  let busy = Promise.resolve();
  const setup = { status: () => ({ ...state }), retry: () => { if (state.state === "failed") busy = run(); }, log };

  const server = createSandboxServer({ data, setup });
  const listen = (port) => new Promise((done, failed) => {
    server.once("error", failed);
    server.listen(port, "127.0.0.1", () => {
      server.off("error", failed);
      done();
    });
  });
  await listen(8791).catch(() => listen(0));
  const url = `http://127.0.0.1:${server.address().port}/`;
  writeFileSync(running, JSON.stringify({ url }));
  log(`serving on ${url}`);
  busy = run();
  show(url);

  const end = () => {
    rmSync(running, { force: true });
    server.close();
    try {
      // Started as the leader of its own process group (Linux, macOS): the tools it started end too.
      if (process.platform !== "win32") process.kill(-process.pid, "SIGTERM");
    } catch {
      // not a leader
    }
    process.exit(0);
  };
  for (const signal of ["SIGINT", "SIGTERM"]) process.once(signal, end);
  const parent = Number(opt("--parent"));
  if (parent) {
    setInterval(() => {
      try {
        process.kill(parent, 0);
      } catch {
        end();
      }
    }, 2000);
  }
  await busy;
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  await main(process.argv.slice(2)).catch((error) => {
    console.error(`mission sandbox: ${error.message}`);
    process.exitCode = 1;
  });
}
