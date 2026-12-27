// SPDX-License-Identifier: GPL-2.0-or-later
// Where things are: this mod, the Project Tiger app it plugs into (read only), the player's own game folder and the
// place on this PC for everything made from the game (never inside the mod folder: that one may be synced or shared).
import { existsSync, lstatSync, mkdirSync, readFileSync, readdirSync, readlinkSync } from "node:fs";
import { homedir } from "node:os";
import { dirname, isAbsolute, join, resolve } from "node:path";
import { createRequire } from "node:module";
import { fileURLToPath } from "node:url";
import { PackageSet, setOodle } from "./pkg.mjs";

export const MOD = resolve(dirname(fileURLToPath(import.meta.url)), "..");
const json = path => { try { return JSON.parse(readFileSync(path, "utf8").replace(/^\uFEFF/, "")); } catch { return undefined; } };
export const about = json(join(MOD, "mod.json")) ?? {};
// The release or checkout Forge works with: FORGE_APP, else mod.json's "app", else the repository this folder lies in.
export const APP = resolve(process.env.FORGE_APP || (about.app ? resolve(MOD, about.app) : resolve(MOD, "..", "..")));

// `base`/ProjectTiger if it can be opened, else the project's former name if anything is there, else ProjectTiger: the rule of
// tools/ps4_setup/d1paths.py user_folder (tests/folder_states.txt).
export function userFolder(base, now = "ProjectTiger", was = "d1reimagined") {
    const a = join(base, now), b = join(base, was);
    try { readdirSync(a); return a; } catch { /* not there, or not a folder */ }
    try { lstatSync(b); } catch (e) { return e.code === "ENOENT" || e.code === "ENOTDIR" ? a : b; }
    try { return resolve(readlinkSync(b).replace(/^\\\\\?\\/, "")) === resolve(a) ? a : b; } catch { return b; }
}
const home = (name, ...rest) => (isAbsolute(process.env[name] ?? "") ? process.env[name] : join(homedir(), ...rest)), windows = process.platform === "win32";
export const CONFIG = userFolder(windows ? process.env.APPDATA || join(homedir(), "AppData", "Roaming") : home("XDG_CONFIG_HOME", ".config"));
export const DATA = userFolder(windows ? process.env.LOCALAPPDATA || join(homedir(), "AppData", "Local") : process.platform === "darwin" ? join(homedir(), "Library", "Application Support") : home("XDG_DATA_HOME", ".local", "share"));
export const TIGER = resolve(process.env.D1_TIGER_DIR || join(APP, "..", "third-party", "Blam-Network_tiger"));
export const FIXTURES = join(APP, "ps4", "fixtures", "56578");
export const HOME = resolve(process.env.FORGE_HOME || join(DATA, "forge"));
export const CACHE = join(HOME, "cache");
export const CREATIONS = resolve(process.env.FORGE_CREATIONS || (existsSync(join(MOD, "creations")) ? join(MOD, "creations") : join(HOME, "creations")));
export const SAMPLES = join(MOD, "samples");

// The game folder, found the way the project finds it (D1_GAME, then paths.json), else beside the mods folder.
export function gameFolder() {
    const config = process.env.D1_PATHS_CONFIG || join(CONFIG, "paths.json");
    const tries = [process.env.D1_GAME, json(config)?.game, join(MOD, "..", "..", "game", "CUSA00219")].filter(Boolean);
    for (const t of tries) if (existsSync(join(t, "packages"))) return resolve(t);
    throw new Error(`No Destiny game folder found (looked in ${tries.join(", ")}). Set it up in Project Tiger first, or set D1_GAME.`);
}

// A setting the player made in the launcher of Project Tiger (launcher.env), or undefined.
export function launcherSetting(name) {
    let text;
    try { text = readFileSync(join(CONFIG, "launcher.env"), "utf8"); } catch { return undefined; }
    for (const l of text.replace(/^\uFEFF/, "").split(/\r?\n/).reverse()) { const m = /^\s*(D1_[A-Z0-9_]+)\s*=\s*(.*?)\s*$/.exec(l); if (m?.[1] === name) return m[2]; }
}

let packages;
export function openGame() {
    if (packages) return packages;
    const poodle = join(TIGER, "packages", "poodle", "dist-cjs", "index.js");
    if (!existsSync(poodle)) throw new Error(`The unpacker of the script host is missing (${poodle}). Start Project Tiger once so it fetches its parts, or set D1_TIGER_DIR.`);
    setOodle(createRequire(import.meta.url)(poodle).decompress);
    mkdirSync(CACHE, { recursive: true });
    packages = new PackageSet(join(gameFolder(), "packages"), { index: join(CACHE, "packages.json"), blocks: 256 });
    return packages;
}

export function readTable(path) {
    const text = readFileSync(path, "utf8").replace(/^\uFEFF/, "");
    return text.split(/\r?\n/).filter(l => l && !l.startsWith("#")).map(l => l.split("\t"));
}
