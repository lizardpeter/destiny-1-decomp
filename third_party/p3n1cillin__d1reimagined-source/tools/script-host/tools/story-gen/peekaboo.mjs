// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
import { READY } from "../strike-gen/build.mjs";
import { sections, plainObjective } from "./batch14_common.mjs";

const world = "quest_peekaboo";
const note = "Blighted Coven (261). Phase and wave order are ours, inferred from 56578 names and slice membership. The exterior blights use their defenders as a stand-in. Destruction is not reported here. Inside, clear the numbered groups and reach quarantine before the wizards.";
const objective = plainObjective(world);
const FX = "bundle_047e61e7";
export const spec = {
  generic: true, // the device orders below must not count as hand-tuned squads (build.mjs)
  world,
  phaseBundle: world,
  start: ["0x6aa103db","exterior_phase"],
  rootComment: note,
  encountersComment: note,
  regionsComment: "The region hashes and the start slice are the world table's (the start from its live capture, batch 2026-11b).",
  extraClasses: [[objective.cls, objective.text]],
  binds: { 2: [["quarantine_trigger", "quarantine_volume"]] },
  phases: [
    {
      name: "exterior_phase",
      region: "0x6aa103db",
      short: "destroy_blights_objective",
      comment: "Ours, inferred from the objective and encounter rows. The exterior blights use their defenders as a stand-in. Destruction is not reported here. Inside, clear the numbered groups and reach quarantine before the wizards.",
      instances: [["quest_peekaboo_objective","destroy_blights_objective"]],
      encs: ["bundle_feb5625c"],
      handles: [FX],
      body: `${READY}
${FX}.show_taken()
destroy_blights_objective.announce()
bundle_feb5625c.begin_attack()
sleep_until(bundle_feb5625c.attack_cleared())
destroy_blights_objective.finish()`,
    },
    {
      name: "interior_phase",
      region: "0x6aa103db",
      short: "kill_taken_objective",
      comment: "Ours, inferred from the objective and encounter rows. The exterior blights use their defenders as a stand-in. Destruction is not reported here. Inside, clear the numbered groups and reach quarantine before the wizards.",
      instances: [["quest_peekaboo_objective","kill_taken_objective"]],
      encs: ["bundle_e4ae268a"],
      body: `kill_taken_objective.announce()
bundle_e4ae268a.begin_attack()
sleep_until(bundle_e4ae268a.attack_cleared())
kill_taken_objective.finish()`,
    },
    {
      name: "blackout_phase",
      region: "0x6aa103db",
      short: "kill_wizards_objective",
      comment: "Ours, inferred from the objective and encounter rows. The exterior blights use their defenders as a stand-in. Destruction is not reported here. Inside, clear the numbered groups and reach quarantine before the wizards.",
      instances: [["quest_peekaboo_objective","kill_wizards_objective"]],
      outro: true,
      encs: ["bundle_95839a41"],
      decls: [["trigger_volume","quarantine_volume"],["player_trigger","quarantine_trigger"]],
      handles: [FX],
      body: `kill_wizards_objective.announce()
${FX}.hide_taken()
sleep_until(quarantine_trigger.is_triggered())
bundle_95839a41.begin_attack()
sleep_until(bundle_95839a41.attack_cleared())
kill_wizards_objective.finish()
sleep(3)  # ours, as in other quests
set_activity_complete()`,
    },
  ],
  encounters: [
    {
      bundle: FX,
      id: 0x047e61e7,
      header: "The Taken effect (taken_fx_device, a device), alone in its bundle (0x047e61e7; no name found for it). One run of the live capture creates it at 0.9 at the start and takes it to 0 as the wizards objective is announced (capture).",
      body(e) {
        e.decl("device", "taken_fx_device");
        return `def show_taken():
    taken_fx_device.set_device_position(0.9)

def hide_taken():
    taken_fx_device.set_device_position(0)`;
      },
    },
    {
      bundle: "bundle_feb5625c",
      id: 0xfeb5625c,
      header: note,
      body(e) {
        const waves = [[/^polyp_[abcd]_.*_squad$/, /^sniper_squads$/]];
        return sections(e, { attack: waves.map((pw) => ({ pw })) });
      },
    },
    {
      bundle: "bundle_e4ae268a",
      id: 0xe4ae268a,
      header: note,
      body(e) {
        const waves = [[/^l0_/], [/^l1_/], [/^l2_/]];
        return sections(e, { attack: waves.map((pw) => ({ pw })) });
      },
    },
    {
      bundle: "bundle_95839a41",
      id: 0x95839a41,
      header: note,
      body(e) {
        const waves = [["blackout_shadow_squads", "blackout_wizard_squads"]];
        return sections(e, { attack: waves.map((pw) => ({ pw })) });
      },
    },
  ],
};
