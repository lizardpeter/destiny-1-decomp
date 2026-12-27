// SPDX-License-Identifier: GPL-2.0-or-later
// Playing as yourself: a private copy of the Guardian Project Tiger keeps on this PC, for one session. The saves
// themselves are only read; whatever a session earns or loses stays in its copy.
//
// The copy starts like a Guardian who has never played, because only then does the game start an activity by itself at
// sign-in (which the host answers with the creation). It works for every class and level.
import { spawnSync } from "node:child_process";
import { cpSync, existsSync, mkdirSync, readFileSync, writeFileSync } from "node:fs";
import { join } from "node:path";
import { APP, DATA } from "./project.mjs";

// The profile object of build 56578 (family 4, type 1): its size, what is worn, the activity it stands in, what it has done.
const SIZE = 0x7378, EQUIPPED = 0x2b80, ACTIVITY = [0x2c20, 0x2c40], DONE = 0x53c0, DONE_COUNT = 2200, OBJECT = "0x80801743";
const number = v => BigInt(typeof v === "string" && !/^0x/i.test(v) ? `0x${v}` : v), json = path => JSON.parse(readFileSync(path, "utf8").replace(/^\uFEFF/, ""));

export const storeFolder = () => join(DATA, "player-store");
const account = v => `account-${number(v).toString(16).padStart(16, "0")}.json`;

// Who would play: { name of the class, level }, or undefined without a usable save.
export function whoAmI() {
    try { const { hero, image } = open(storeFolder()); return { kind: ["Titan", "Hunter", "Warlock"][image[10]] ?? "Guardian", level: hero.summary.level }; } catch { return undefined; }
}

function open(store) {
    let ids, data, hero, image, local;
    try {
        ids = json(join(store, "identities.json")); local = ids.players.local; data = json(join(store, account(local.account))); hero = data.characters[local.character];
        image = Buffer.from(hero.profile_object, "base64");
    } catch { throw new Error("There is no saved Guardian of yours to copy."); }
    const worn = Object.entries(hero.summary.equipped).map(([slot, id]) => [Number(slot), number(id)]), items = new Set(hero.items.filter(i => i.element).map(i => number(i.soid)));
    const whole = ids.schema === 1 && data.schema === 1 && data.player === "local" && data.account_soid === local.account && hero.profile_soid === local.profile && image.length === SIZE && image.readBigUInt64LE(0) === number(local.profile)
        && hero.roster && worn.length && worn.every(([slot, id]) => items.has(id) && slot < 20 && image.readBigUInt64LE(EQUIPPED + 8 * slot) === id);
    if (!whole) throw new Error("Your saved Guardian looks different from what Forge knows.");
    return { ids, local, data, hero, image };
}

// Writes the copy into `session` and returns the settings that use it.
export function ownGuardian(session) {
    const { ids, local, data, hero, image } = open(storeFolder());
    image.fill(0, ...ACTIVITY);
    for (const [flag, value] of [[40, 0], [41, 0], [673, 2]]) image[DONE + flag] = value;       // the first mission not played yet, and CONTINUE
    const done = image.subarray(DONE, DONE + DONE_COUNT);
    Object.assign(hero.summary, { activity: null, completion_subs: Object.fromEntries([...done].map((v, i) => [String(i), v]).filter(([, v]) => v)) });
    Object.assign(hero, { current: null, next_activity: null, checkpoints: {} });
    for (const first of ["164", "165"]) { delete hero.completions?.[first]; delete hero.started?.[first]; }
    const wire = encode(session, image);
    Object.assign(hero, { profile_object: image.toString("base64"), profile: wire.toString("base64"), profile_stale: false });
    ids.players = { local };
    Object.assign(data, { characters: { [local.character]: hero }, history: [] });
    const store = join(session, "guardian");
    mkdirSync(store, { recursive: true });
    writeFileSync(join(store, "identities.json"), JSON.stringify(ids));
    writeFileSync(join(store, account(local.account)), JSON.stringify(data));
    return { D1_STORE: "1", D1_STORE_DIR: store, D1_STORE_PLAYER: "local", D1_CREATE_IF_NEW: "0", D1_CHARACTER_SELECT: "0" };
}

// Every Guardian on this PC as they are, copied for a session that starts in orbit. Undefined without any.
export function storeCopy(session) {
    if (!whoAmI()) return undefined;
    const store = join(session, "guardian");
    cpSync(storeFolder(), store, { recursive: true });
    return { D1_STORE: "1", D1_STORE_DIR: store, D1_STORE_PLAYER: "local", D1_CREATE_IF_NEW: "0" };
}

// Python 3 as this PC calls it: [program, arguments in front].
// The app brings a Python of its own; any other will do as well.
export const python = () => [[join(APP, "bin", "python", "python.exe"), []], ["py", ["-3"]], ["python", []], ["python3", []]].find(([c, a]) => spawnSync(c, [...a, "--version"], { windowsHide: true }).status === 0);

// The profile as it goes over the wire, written by the project's own codec and read back to be sure.
function encode(session, image) {
    const py = python(), env = { ...process.env, PYTHONIOENCODING: "utf-8" };
    if (!py) throw new Error("Python 3 is needed for it.");
    const oracle = ["d1-oracle.exe", "d1-oracle"].map(n => join(APP, "bin", "servers", n)).find(existsSync), elf = spawnSync(py[0], [...py[1], "-B", join(APP, "tools", "ps4_setup", "d1paths.py"), "eboot"], { cwd: APP, env, encoding: "utf8", windowsHide: true });
    if (!oracle || elf.status !== 0) throw new Error("The project's own tools for it are missing.");
    const dir = join(session, "codec"), at = n => join(dir, n), use = args => { const r = spawnSync(oracle, ["object", "--tag", OBJECT, ...args], { cwd: APP, env: { ...env, D1_EBOOT: elf.stdout.trim() }, windowsHide: true, maxBuffer: 1e8 }); if (r.status !== 0) throw new Error("The project's codec refused it."); return r.stdout; };
    mkdirSync(dir, { recursive: true });
    writeFileSync(at("raw.obj"), image);
    const said = use(["--obj-file", at("raw.obj"), "--out", at("profile.bin")]);
    use(["--decode-file", at("profile.bin"), "--out-obj", at("check.obj")]);
    if (!said.includes("IDENTICAL") || !readFileSync(at("check.obj")).equals(image)) throw new Error("The project's codec does not give it back unchanged.");
    return readFileSync(at("profile.bin"));
}
