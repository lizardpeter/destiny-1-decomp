// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Objects a step is about, or that stand in an encounter as a hazard, in the Rise of Iron worlds that have no recording of the
// original (recorded.mjs does the worlds that have one). The rows and their bundle are from the content export; which step they
// are placed in is ours. Every generator calls applyObjects() after applyRecorded(); running it again changes nothing.
// Never placed: blockers and doors (nothing would remove them), turrets (they need their own power logic), what belongs to an
// enemy variant that is not written, and what the rows name for an enemy side (the Hive's bone traps and pheromone clouds)
// without tying it to the enemies a step places. FAMILY and LEFT_OUT are walked by test/area_objects.test.mjs.

import { existsSync, readFileSync, readdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { addHandle, afterStep, atStart, declare, edit, method } from "./recorded.mjs";

const SCRIPTS = fileURLToPath(new URL("../../../../ps4/scripts/56578", import.meta.url));
const HDR = "# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project\n# SPDX-License-Identifier: GPL-2.0-or-later\n";
const README_HEAD = "## Objects placed for a step (ours)";
const COMMENT = "# objects of the area: the rows are the content's, the step they are placed in is ours";

// "name[]" is every index of a row family the export has
const num = (prefix, list, leaf) => list.map((n) => `${prefix}${n}${leaf}`);
const CLOUD = ".o_siva_tendril_cloud";

// world, phase number, encounter file, rows. after: the line of the phase's main() the objects are made behind (else first).
// end: rows whose destruction also ends the step, and the step's waits that take it. The step's own fights still end it.
export const SITES = [
  {
    world: "strike_oath", phase: 2, enc: "enc_oath_bunker",
    rows: [...["a", "b", "c"].map((c) => `nanite_colony_${c}[]${CLOUD}`), "oath_bunker_tripwire[]"],
    end: { rows: ["a", "b", "c"].map((c) => `nanite_colony_${c}[]${CLOUD}`), waits: ["outside_cleared()", "inside_cleared()"] },
  },
  { world: "strike_oath", phase: 5, enc: "enc_oath_silo", rows: ["d", "e", "f"].map((c) => `nanite_colony_${c}[]${CLOUD}`) },
  {
    world: "strike_starfish", phase: 2, enc: "enc_refinery_starfish",
    rows: ["o_fallen_tripwire[]", "o_fallen_tripwire_behavior[]", `o_siva_cloud_train[]${CLOUD}`],
  },
  { world: "strike_starfish", phase: 5, enc: "enc_blast_starfish", rows: [`o_siva_cloud_blast[]${CLOUD}`] },
  { world: "strike_starfish", phase: 6, enc: "enc_ship_starfish", rows: [`o_siva_cloud_ship[]${CLOUD}`] },
  { world: "strike_turtle_dlc03", phase: 2, enc: "enc_turtle_uppercitadel_dlc03", rows: [`pf_siva_tendril_cloud[]${CLOUD}`] },
  { world: "strike_turtle_dlc03", phase: 3, enc: "enc_turtle_lowercitadel_dlc03", rows: [`pf_siva_tendril_cloud[]${CLOUD}`] },
  { world: "strike_dolphin_dlc03", phase: 2, enc: "enc_dolphin_dome_c_dlc03", rows: [`pf_base_siva_tendril_cloud[]${CLOUD}`] },
  { world: "strike_dolphin_dlc03", phase: 4, enc: "enc_dolphin_dome_c_dlc03", rows: [`pf_array_siva_tendril_cloud[]${CLOUD}`] },
  { world: "strike_dolphin_dlc03", phase: 7, enc: "enc_dolphin_dome_hive_dlc03", rows: [`pf_siva_tendril_cloud[]${CLOUD}`] },
  { world: "mission_beagle", phase: 6, enc: "bundle_9cf102d4", rows: [`siva_tendril_cloud_1${CLOUD}`] },
  {
    world: "mission_hound", phase: 4, enc: "bundle_7aae6008", after: "bunker_destroy_generators_generic_obj.announce()",
    rows: num("bunker_int_destruct_", [1, 2], CLOUD),
    end: { rows: num("bunker_int_destruct_", [1, 2], CLOUD), waits: ["top_cleared()"] },
  },
  {
    world: "mission_hound", phase: 5, enc: "bundle_56182075", after: "trenches_destroy_aaguns_generic_obj.announce()",
    rows: [
      ...num("turret_aagun_destruct_", [1, 2, 3], CLOUD),
      ...num("hound_turret_siva_tendril_cloud_", [1, 2, 3, 4, 5, 6, 8, 10, 11, 12, 13, 14], CLOUD),
      ...["01_1", "01_2", "02_1", "02_2", "03_1", "03_2"].map((n) => `hound_tendril_cloud_bunker${n}${CLOUD}`),
    ],
    end: { rows: num("turret_aagun_destruct_", [1, 2, 3], CLOUD), waits: ["trenches_cleared()"] },
  },
  { world: "mission_word", phase: 2, enc: "bundle_d1b72768", rows: [`siva_tendril_cloud[]${CLOUD}`] },
  { world: "mission_word", phase: 5, enc: "bundle_7af7ed6c", rows: [`siva_tendril_cloud[]${CLOUD}`] },
];

// The row names that are hazards or things to destroy: each object row of these in a scripted world without a recording is
// created by its scripts (placed above, or by the script's own spec) or has a reason below.
export const FAMILY = /siva|tendril|cloud|tripwire|bone_?trap|nanite|growth|destruct|mine|laser/i;

const BONE = [/bone_?trap/, "bone traps: the rows name them the Hive's and no row ties one to the enemies a step places"];
const PHEROMONE = [/pheromone_cloud/, "pheromone clouds: the Hive's (the rows of The Wretched Eye name them so) and no row ties one to the enemies a step places"];

// world -> [row names, why they stay out]
export const LEFT_OUT = {
  strike_oath: [BONE, PHEROMONE],
  strike_starfish: [
    BONE,
    [/laserweb/, "laser webs: no row switches one off, and whether a web can be passed is not known"],
    [/tripwire_nutblock/, "blockers beside the tripwires: nothing would remove them"],
  ],
  strike_turtle_dlc03: [BONE],
  strike_dolphin_dlc03: [PHEROMONE, [/^o_fallen_laser_(behavior|nutblock)/, "a laser's behaviour object and blocker: no row switches it off"]],
  raid_promise: [[/^o_(webmine|laser_web)\[/, "the raid's mines and laser webs: the raid is not changed here (census only)"]],
  quest_screw_dlc01: [[/^spawn_cloud_on_players$/, "it makes a cloud on the players, and nothing says when"]],
  strike_lobster: [[/^taken_mine_/, "mines of the Taken variant, which is not written"]],
  mission_beagle: [[/^o_laser_(wall|blocker)$/, "a laser wall and its blocker: nothing would remove them"]],
  mission_memory: [
    [/^o_siva_area_of_denial_/, "SIVA areas of denial: whether one is a wall is not known"],
    [/\.o_siva_(scan|interactable)$/, "no hazard: a scan and an interact object of a hint"],
  ],
  mission_mutt: [[/siva_(cables|angry|iron_lord_sack)|escape_siva_debris/, "no hazard by their names (cables, story objects, escape debris); whether the debris shuts a way is not known"]],
  mission_pug: [
    [/^o_siva_volume_cloud_/, "cloud walls of the boss arena: nothing would remove them"],
    [/^o_siva_sepiks_idle_power$/, "no hazard by its name: the boss's idle effect"],
  ],
};

// what else stays out, for the READMEs of the worlds written here
const OTHER = {
  strike_oath: "The punisher, the blocker and the doors, the three seraph turrets, the ammo drops.",
  strike_starfish: "The nut blockers and pushers, the Hive objects, the turrets, the doors, the ammo drops.",
  mission_beagle: "The rocketyard's Hive attack object.",
  mission_hound: "The shield barriers, the anti-air turrets and their guns, the ammo drops.",
  mission_word: "The seraph turrets, the container doors.",
};

const bundleOf = (text) => {
  const m = /^@activity_bundle\(\s*(0x[0-9a-fA-F]+|"[^"]+")\s*\)/m.exec(text);
  return !m ? undefined : m[1].startsWith("0x") ? Number(m[1]) >>> 0 : fnv(m[1].slice(1, -1));
};
const fnv = (s) => [...Buffer.from(s)].reduce((h, c) => (Math.imul(h, 0x01000193) ^ c) >>> 0, 0x811c9dc5) >>> 0;

// the export's rows a "name[]" pattern stands for, in index order; throws when the bundle has none
export function expand(rows, pattern) {
  const [head, tail] = pattern.split("[]");
  if (tail === undefined) {
    if (rows.get(pattern) !== 4) throw new Error(`no object row ${pattern}`);
    return [pattern];
  }
  const out = [];
  while (rows.has(`${head}[${out.length}]${tail}`)) out.push(`${head}[${out.length}]${tail}`);
  if (!out.length || out.some((n) => rows.get(n) !== 4)) throw new Error(`no object rows ${pattern}`);
  return out;
}

// declares a row: a plain or array object, or a member of a prefab class shared by every prefab with that member
function declareRow(text, top, world, pattern, rows) {
  const [full] = expand(rows, pattern);
  const dot = full.lastIndexOf(".");
  const stem = dot < 0 ? full : full.slice(0, dot);
  const array = /\[0\]$/.test(stem) ? stem.slice(0, -3) : undefined;
  let type = "object";
  if (dot >= 0) {
    const leaf = full.slice(dot + 1);
    type = `${world}_area_${leaf}`;
    const file = path.join(top, `${type}.esu`);
    if (!existsSync(file)) writeFileSync(file, `${HDR}#\n# es\\${world}\\${type}.esu\n#\n# A prefab's ${leaf} row, placed by the encounter it stands in. Our name for the class.\n\nobject ${leaf}\n`);
  }
  if (array === undefined) return declare(text, `${type} ${stem}`, stem);
  return declare(text, `static_array<${type}, ${expand(rows, pattern).length}> ${array}`, array);
}

const goneName = (phase) => `targets_gone_${phase}`;

function applySite(top, site, rows) {
  const { world, phase, enc, after, end } = site;
  const names = site.rows.flatMap((p) => expand(rows, p));
  edit(path.join(top, world, `${enc}.es`), (text) => {
    for (const pattern of site.rows) text = declareRow(text, top, world, pattern, rows);
    text = method(text, `place_area_${phase}`, names.map((n) => `    ${n}.create()`), COMMENT);
    if (!end) return text;
    const gone = end.rows.flatMap((p) => expand(rows, p)).flatMap((n) => [`    if ${n}.is_alive():`, "        return false"]);
    return method(text, goneName(phase), [...gone, "    return true"], "# objects of the area: all reported destroyed by the client");
  });
  const root = readFileSync(path.join(top, `${world}.es`), "utf8").replace(/\r\n/g, "\n");
  const mission = [...root.matchAll(/^(\w+) \w+$/gm)].map((m) => m[1]).filter((m) => m.startsWith(world) && /_mission\d+$/.test(m))[phase - 1];
  edit(path.join(top, world, `${mission}.esp`), (text) => {
    const call = `    ${enc}.place_area_${phase}()`;
    text = addHandle(text, enc);
    text = after ? afterStep(text, "main", after, [call]) : atStart(text, "main", [call]);
    for (const wait of end?.waits ?? []) {
      const or = `${enc}.${goneName(phase)}()`;
      const lines = text.split("\n");
      const at = lines.findIndex((l) => l.trim().startsWith("sleep_until(") && l.includes(`${enc}.${wait}`));
      if (at < 0) throw new Error(`${world} phase ${phase}: no wait with ${wait}`);
      if (!lines[at].includes(or)) lines[at] = lines[at].replace(/\)$/, ` or ${or})`);
      text = lines.join("\n");
    }
    return text;
  });
}

function note(out, world, sites, rows, own) {
  const file = path.join(out, world, "README.md");
  if (!existsSync(file)) return;
  edit(file, (text) => {
    const lines = sites.map((s) => `- phase ${s.phase}: ${s.rows.map((p) => `\`${p}\` (${expand(rows(s), p).length})`).join(", ")}${s.end ? `; the step also ends when the client reports all of \`${s.end.rows.join("`, `")}\` destroyed (where the client's object reports are read, today only in the raids, so not here)` : ""}`);
    const out_ = (LEFT_OUT[world] ?? []).map(([re, why]) => `- ${why} (${own.filter((n) => re.test(n)).length} rows)`);
    const left = [...out_, ...(OTHER[world] ? [`- ${OTHER[world]}`] : [])];
    const block = `${README_HEAD}\n\nWritten by \`tools/script-host/tools/strike-gen/objects.mjs\`. This replaces anything above that calls these rows not written. The\nrows are the content's; that they are made and in which step is ours. Offline only: whether they appear, and whether the client\nreports a destroyed one, has not been seen in the game.\n\n${lines.join("\n")}${left.length ? `\n\nLeft out:\n\n${left.join("\n")}` : ""}\n`;
    const at = text.indexOf(README_HEAD);
    if (at < 0) return `${text.replace(/\n+$/, "")}\n\n${block}`;
    const next = text.indexOf("\n## ", at + README_HEAD.length);
    return text.slice(0, at) + block + (next < 0 ? "" : text.slice(next));
  });
}

// the object row names of the bundles a world's own scripts name (the world's other bundles are patrol and public content)
export function ownRows(top, world, bundles) {
  const files = [path.join(top, `${world}.es`), ...readdirSync(path.join(top, world)).filter((f) => f.endsWith(".es")).map((f) => path.join(top, world, f))];
  const ids = new Set(files.map((f) => bundleOf(readFileSync(f, "utf8").replace(/\r\n/g, "\n"))));
  return bundles.filter((b) => ids.has(b.bundle >>> 0)).flatMap((b) => b.rows.filter((r) => r.typeId === 4).map((r) => r.name));
}

export function applyObjects(out = process.env.D1_STRIKE_GEN_OUT ?? SCRIPTS) {
  const exports = process.env.D1_BUNDLES_DIR ?? process.argv[2];
  for (const [world, sites] of Map.groupBy(SITES, (s) => s.world)) {
    const file = path.join(exports ?? "", `${world}.json`);
    const top = path.join(out, world, "es", world);
    if (!existsSync(top) || !existsSync(file)) continue;
    const bundles = JSON.parse(readFileSync(file, "utf8")).bundles;
    const rowsOf = (s) => {
      const id = bundleOf(readFileSync(path.join(top, world, `${s.enc}.es`), "utf8").replace(/\r\n/g, "\n"));
      return new Map(bundles.find((b) => b.bundle >>> 0 === id).rows.map((r) => [r.name, r.typeId]));
    };
    for (const s of sites) applySite(top, s, rowsOf(s));
    note(out, world, sites, rowsOf, ownRows(top, world, bundles));
  }
}

if (process.argv[1] && fileURLToPath(import.meta.url) === path.resolve(process.argv[1])) applyObjects();
