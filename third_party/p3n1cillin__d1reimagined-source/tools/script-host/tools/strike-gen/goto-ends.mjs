// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The ending and arming rules of the non-portal strike worlds (strike_*), applied to the text a generator writes (after the arming
// pass of arm.mjs). Both writers (strike-gen/lib.mjs `write`, ttk-a/lib.mjs `write`) call `strikeRules(file, text)`; files outside
// ps4/scripts/56578/strike_<name>/es/ are returned unchanged. The rules are ours, inferred from an objective ending in a trigger row
// and from tester runs (Winter's Run and The Sunless Cell, 16 Dec) where a fight that was never reported cleared held a phase
// whose objective only asked for a place:
//   1. A phase whose only objective ends at a place (its own player trigger) ends on that trigger alone. The encounter keeps running
//      on its own thread; the phase no longer also waits for the encounter's clear. (`GOTO_ENDS`: the exact lines taken out.)
//   2. A scene script arms its place triggers when it starts, not after the fights before it. A trigger the party passed during an
//      earlier fight stays fired. (`hoistSceneArms`, every .es of these worlds.) Phase mains listed in `HOIST_MAIN` do the same.
//   3. A trigger that is only polled (a `def` returning is_triggered()) and is reset nowhere is armed where its encounter begins
//      (`POLLED_ARMS`): a trigger nobody armed is never reported.
//   4. A place wait that has an encounter beside it also ends when that encounter's own clear flag is set (`OR_CLEAR`, the same fallback
//      as the King of the Mountain gondola fix): a place the client never reports (a trigger behind a door nothing opens) no longer holds
//      the phase for good when the squads of the encounter are dead. Ours; a wait that already waits on that clear is left as it is.
// Phases tied to a kill, defend, carry or door objective, boss phases, and phases that hold several objectives are not touched.

const RULE = `# Ends at its place (ours: inferred from the objective ending in a trigger row and from tester runs, where
# the fight beside it was never reported cleared and the phase never ended): the place trigger is armed
# first and the phase ends on it alone; the encounter keeps running on its own thread.
`;

const W = (world, n) => `${world}/es/${world}/${world}/${world}_mission${n}.esp`;

// path suffix -> exact text taken out, and any other exact replacements
const GOTO_ENDS = {
  [W("strike_pandora", 1)]: {
    drop: ["    sleep_until(enc_block_pandora.block_cleared())\n"],
    swap: [["ends once they are dead and the party is at the block", "ends when the party is at the block or they are dead"]],
  },
  [W("strike_overlord", 1)]: { drop: ["    sleep_until(enc_hold_overlord.bay_cleared())\n"] },
  [W("strike_overlord", 4)]: { drop: ["    sleep_until(enc_deck_overlord.deck_cleared())\n"] },
  [W("strike_kingpin", 6)]: { drop: ["    sleep_until(strike_kingpin_reactor.outer_cleared())\n"] },
  [W("strike_oyster", 3)]: { drop: ["    sleep_until(bundle_f35bc347.eye_cleared())\n"] },
  [W("strike_oyster", 4)]: { drop: ["    sleep_until(bundle_f35bc347.bay_cleared())\n"] },
  [W("strike_oyster", 6)]: { drop: ["    sleep_until(bundle_f35bc347.chase_cleared())\n"] },
  [W("strike_turtle_dlc03", 3)]: { drop: ["    sleep_until(enc_turtle_lowercitadel_dlc03.lower_cleared())\n"] },
  [W("strike_turtle_dlc03", 4)]: { drop: ["    sleep_until(enc_turtle_wormway_dlc03.fallen_cleared())\n"] },
  [W("strike_reliquary", 5)]: {
    drop: ["    sleep_until(enc_crypt_reliquary.fodder_cleared())\n", "    pt_catwalkentry.reset()\n    sleep_until(pt_catwalkentry.is_triggered())\n"],
  },
};

// place waits that also end on the encounter's clear flag: phase suffix -> [wait, clear]. Applied after GOTO_ENDS. kingpin is not listed.
const OR_CLEAR = {
  [W("strike_dolphin_dlc03", 5)]: [["pt_array.is_triggered()", "enc_dolphin_array_dlc03.array_cleared()"]],
  [W("strike_dolphin_dlc03", 7)]: [["obj_r1_s2_strike2_phase05_m1_1.reached()", "enc_dolphin_dome_hive_dlc03.hillside_cleared()"]],
  [W("strike_lobster", 1)]: [["engineering_bubble_objective.reached()", "enc_engineering_lobster.floors_cleared()"]],
  [W("strike_lobster", 3)]: [["trigger_volume_dig_site.reached()", "enc_dig_site_lobster.approach_cleared()"]],
  [W("strike_overlord", 1)]: [["pf_enter_hold.reached()", "enc_hold_overlord.bay_cleared()"]],
  [W("strike_overlord", 4)]: [["pf_enter_deck.reached()", "enc_deck_overlord.deck_cleared()"]],
  [W("strike_oyster", 3)]: [["eye_trigger_volume_objective.reached()", "bundle_f35bc347.eye_cleared()"]],
  [W("strike_oyster", 4)]: [["bay_trigger_volume_objective.reached()", "bundle_f35bc347.bay_cleared()"]],
  [W("strike_oyster", 6)]: [["depot_trigger_volume_objective.reached()", "bundle_f35bc347.chase_cleared()"]],
  [W("strike_pandora", 1)]: [["pf_objective_block.reached()", "enc_block_pandora.block_cleared()"]],
  [W("strike_reliquary", 5)]: [["trigger_volume_objective_crypt.reached()", "enc_crypt_reliquary.fodder_cleared()"]],
  [W("strike_starfish", 2)]: [
    ["obj_s1_phase01_m1.reached()", "enc_refinery_starfish.trash_cleared()"],
    ["pt_wake_playfight01.is_triggered()", "enc_refinery_starfish.trash_cleared()"],
  ],
  [W("strike_tracker", 3)]: [["pf_obj_goto_northerntides.reached()", "strike_tracker_northerntides.approach_cleared()"]],
  [W("strike_turtle_dlc03", 3)]: [["pf_tv_lowercitadel_entrance.reached()", "enc_turtle_lowercitadel_dlc03.lower_cleared()"]],
  [W("strike_turtle_dlc03", 4)]: [
    ["pf_tv_follow_to_wormway.reached()", "enc_turtle_wormway_dlc03.fallen_cleared()"],
    ["pf_tv_push_through_hall.reached()", "enc_turtle_wormway_dlc03.fallen_cleared()"],
  ],
};
const OR_NOTE = "    # Ends at the place or when the encounter's squads are dead (ours): the place trigger may never be reported.\n";

// phase mains that arm their later triggers first (the waits stay where they are)
const HOIST_MAIN = {
  [W("strike_pandora", 6)]: { first: "    pf_generic_cell_intro.announce()\n", triggers: ["pt_bridge01", "pt_enter_bosspit"] },
};

// a polled trigger nothing resets: [file suffix, text the arm goes after, trigger]
const POLLED_ARMS = [
  ["strike_oyster/es/strike_oyster/strike_oyster/bundle_6e792092.es", "def begin_gateway():\n", "pt_exit_launchtubes"],
  ["strike_tracker/es/strike_tracker/strike_tracker/strike_tracker_northerntides.es", "def begin_approach():\n", "pt_gate"],
];

// a polled trigger that needs a function of its own: [file suffix, old text, new text]
const EDITS = [
  ["strike_tracker/es/strike_tracker/strike_tracker/strike_tracker_tracker.es", "def revealed():\n", "def arm_reveal():\n    # Armed before anything waits on it: nothing else resets this trigger, and a trigger nobody armed is never reported (ours).\n    pt_reveal_boss.reset()\n\ndef revealed():\n"],
  [W("strike_tracker", 5), "    pf_obj_enter_tracker.announce()\n    sleep_until(strike_tracker_tracker.revealed())\n", "    pf_obj_enter_tracker.announce()\n    strike_tracker_tracker.arm_reveal()\n    sleep_until(strike_tracker_tracker.revealed())\n"],
];

const ARM_NOTE = "    # Armed before anything waits on it: nothing else resets this trigger, and a trigger nobody armed is never reported (ours).\n";
const SCENE_NOTE = [
  "    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an",
  "    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs",
  "    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.",
];

function once(text, old, file) {
  const n = text.split(old).length - 1;
  if (n !== 1) throw new Error(`strike rules: ${file}: expected one match, found ${n}: ${JSON.stringify(old)}`);
}

export function hoistSceneArms(text) {
  const L = text.split("\n");
  const out = [];
  let i = 0;
  while (i < L.length) {
    const l = L[i];
    if (!/^script \w+\(\):/.test(l)) { out.push(l); i++; continue; }
    let j = i + 1;
    while (j < L.length && (L[j].startsWith(" ") || L[j] === "")) j++;
    let body = L.slice(i + 1, j);
    let k = body.length;
    while (k > 0 && body[k - 1] === "") k--;
    const tail = body.slice(k);
    body = body.slice(0, k);
    let lead = 0;
    while (lead < body.length && /^ {4}\w+\.reset\(\)$/.test(body[lead])) lead++;
    const rest = body.slice(lead);
    const hoist = rest.filter((x) => /^ {4}\w+\.reset\(\)$/.test(x));
    if (hoist.length) body = [...SCENE_NOTE, ...body.slice(0, lead), ...hoist, ...rest.filter((x) => !hoist.includes(x))];
    out.push(l, ...body, ...tail);
    i = j;
  }
  return out.join("\n");
}

export function strikeRules(file, text) {
  const path = String(file).replace(/\\/g, "/");
  const m = /(strike_[a-z0-9_]+\/es\/.*)$/.exec(path);
  if (!m) return text;
  const rel = m[1];
  let out = text;
  if (/\.es$/.test(rel)) {
    out = hoistSceneArms(out);
    for (const [suffix, after, trig] of POLLED_ARMS) {
      if (!rel.endsWith(suffix)) continue;
      once(out, after, rel);
      out = out.replace(after, `${after}${ARM_NOTE}    ${trig}.reset()\n`);
    }
  }
  for (const [suffix, old, next] of EDITS) {
    if (!rel.endsWith(suffix)) continue;
    once(out, old, rel);
    out = out.replace(old, next);
  }
  const ends = GOTO_ENDS[rel];
  if (ends) {
    for (const d of ends.drop) { once(out, d, rel); out = out.replace(d, ""); }
    for (const [a, b] of ends.swap ?? []) {
      // the header comment wraps: match across a comment line break
      const re = new RegExp(a.split(" ").join("\\s+#?\\s*"));
      if (!re.test(out)) throw new Error(`strike rules: ${rel}: no match for ${a}`);
      out = out.replace(re, b);
    }
    once(out, "script main():\n", rel);
    out = out.replace("script main():\n", `${RULE}script main():\n`);
  }
  for (const [trig, clear] of OR_CLEAR[rel] ?? []) {
    const old = `    sleep_until(${trig})\n`;
    once(out, old, rel);
    out = out.replace(old, () => `${OR_NOTE}    sleep_until(${trig} or ${clear})\n`);
  }
  const hm = HOIST_MAIN[rel];
  if (hm) {
    once(out, hm.first, rel);
    for (const t of hm.triggers) { once(out, `    ${t}.reset()\n`, rel); out = out.replace(`    ${t}.reset()\n`, ""); }
    out = out.replace(hm.first, `${hm.triggers.map((t) => `    ${t}.reset()\n`).join("")}${hm.first}`);
    out = out.replace("script main():\n", `# Place triggers are armed first, not after the fights before them: a trigger the party passed earlier stays fired (ours,\n# inferred from tester runs). The waits stay in their order.\nscript main():\n`);
  }
  return out;
}
