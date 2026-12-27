// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
import { READY, build } from "../strike-gen/build.mjs";
import { squadSetClass } from "./batch9_common.mjs";

export const W = "act_moon_m7_selection";
const SEL = "enc_selection_m7";
const STR = "enc_strength_m7";
const LT = "enc_launchtubes_m7";
// The arena squads of the selection bundle, in the order of its rows: the wizards (each with a major wizard actor), the knights, the
// thralls, the troopers and the two minion troopers.
const TROOPERS = ["a", "b", "c", "d"].map((x) => `sq_arena_a_trooper_${x}`);
const WAKERS = ["a", "b", "c", "d"].map((x) => `sq_arena_a_wizard_${x}`);
const ARENA_SQUADS = [
  ...["a", "b", "c", "d"].map((x) => `sq_arena_a_wizard_${x}`),
  ...["a", "b", "c", "d"].map((x) => `sq_arena_a_knight_${x}`),
  ...["a", "b", "c", "d"].map((x) => `sq_arena_a_thrall_${x}`),
  ...["a", "b", "c", "d"].map((x) => `sq_arena_a_trooper_${x}`),
  "sq_arena_minion_trooper_a", "sq_arena_minion_trooper_b",
];
// The oversoul prefab keeps its squad in the row sp_specops_oversoul.sq_oversoul (and its soul actor in .sq_oversoul__soul).
const OVERSOUL = squadSetClass(
  W,
  "oversoul",
  ["sq_oversoul"],
  "The oversoul prefab as the bundle keeps it (row <name>.sq_oversoul). The script places the squad and waits for it; the prefab's soul actor, crystal and darkness objects and the wizard cast object are not written.",
  "def place_oversoul():\n    sq_oversoul.place()\n    sq_oversoul.activate_temperament(\"temper_combat_no_attack\")\n\ndef wake():\n    sq_oversoul.deactivate_temperament(\"temper_combat_no_attack\")\n\ndef go_berserk():\n    sq_oversoul.activate_temperament(\"temper_crystal_turret_berserk\")\n\ndef oversoul_dead():\n    return sq_oversoul.was_reported_alive() and sq_oversoul.alive_count() == 0"
);

export const spec = {
  world: W,
  phaseBundle: W,
  start: ["accelerator", "moon_m7_phase_launchtubes"],
  pad: 32,
  extraClasses: [OVERSOUL],
  encountersComment: `The encounters are the mission's own bundles, each in the file named for its bundle (the FNV-1 of the file name is the bundle's group id; the names were recovered by hashing candidates against the export's group ids, see the README).`,
  rootComment: `The Wakening (world ${W}; activity 211 and the activities that name the same world). The root starts nothing of its own: it declares the five phase rows it plays of the bundle's six (named ${W}: the FNV-1 of that name is the bundle's group id) in the order they are played, and each phase is the mission file beside it. The sixth, moon_m7_phase_accelerator, is not declared: the live capture (Xbox 360, build 51539) never shows it and nothing places it, so it is unreached (open). Authored for this project from the rows of the content export; the start slice, the objective order and the slice sequence come from one run of that capture of this same world (provenance label capture); the place of the last phase (moon_m7_phase_selection_final) is inferred; the flow inside a phase is read from row names and is ours or inferred wherever it says so. It is not Bungie's script (see the README beside the scripts). The bundle lists the phases in no order. The mission's dialogue and music sequences, its cinematics and checkpoints are not written.`,
  regionsComment: `The regions are the slice sets' own (FNV-1 of the names equals the region hashes: accelerator is slice set 8, launchtubes 24, moonbase 48, selection 80, strength 88). One run of the live capture (Xbox 360, build 51539; label capture) shows the party start in slice 8 and move 8, 48, 24, 88, 80. The first phase plays in the start slice (its goto is active in 8 and done after the party enters 24); the selection phases play in selection (80), the slice their names carry (the selection goto is active in 24 and then 88, the hall goto and the boss in 80). The capture is of one run: it gives the order and the slices, not timings, and no timing is taken from it.`,
  phases: [
    {
      name: "moon_m7_phase_launchtubes",
      region: "accelerator",
      short: "goto the launch tubes (the start)",
      comment: `the start, so once the party is ready the activity goes live here. One objective, goto (a volume with its own trigger): active from the start slice 8 and done once the party reaches its volume, in the launch tubes (slice 24; capture). The launch tubes' rooms are walked while this objective is the active one (a tester report; our data does not show where the goto's volume is, and the next objective, the way through Strength, only starts once the party has reached it), so their gates are opened and their squads armed here, as the objective starts, and not with the next phase (stand-in, ours: the original's trigger for the gates and rooms is not in the rows). The bowl, tube and floor squads of the bundle ${LT} are each placed once a player enters the room's volume, which is the stand-in for the trigger the rows do not give (see the encounter). The phase's monitor pm_launchtubes is declared.`,
      objectives: ["sp_objective_goto"],
      monitors: ["pm_launchtubes"],
      decls: [["location", "launchtubes"]],
      encs: [LT],
      body: `${READY}
sp_objective_goto.announce()
${LT}.begin_tubes()
sleep_until(sp_objective_goto.reached())
sp_objective_goto.finish()`,
    },
    {
      name: "moon_m7_phase_selection",
      region: "selection",
      short: "goto the selection (through Strength)",
      comment: `the way to the selection chamber. One objective, goto (a volume with its own trigger): active in slice 24 and then 88, strength (capture). The two exploders of the strength bundle (sq_m7_exploder1 and sq_m7_exploder2), the squads one run of the live capture serves on the load of slice 88, are placed as the objective starts (ours; whether they must die is not observed). The route doors and gates of Strength open as the objective starts (stand-in, ours: the trigger is not in the rows). The launch tubes (the bundle ${LT}: their gates and their bowl, tube and floor squads) are not started here any more: the party walks those rooms during the first phase's objective, so that phase starts them. The phase's monitor pm_selection is declared; its dialogue trigger (pt_selection_phase_dialog_a) is not written.`,
      objectives: ["sp_objective_goto"],
      monitors: ["pm_selection"],
      decls: [["location", "selection"]],
      encs: [STR],
      body: `sp_objective_goto.announce()
${STR}.place_exploders()
sleep_until(sp_objective_goto.reached())
sp_objective_goto.finish()`,
    },
    {
      name: "moon_m7_phase_selection_hall",
      region: "selection",
      short: "goto the hall, the twist",
      comment: `the hall of the selection. One objective, goto (a volume with its own trigger), active in slice 80 (capture). The left and right twist troopers of the selection bundle (sq_twist_left_trooper and sq_twist_right_trooper), the squads one run of the live capture serves, are placed as the objective starts (ours; which slice load they came with, and whether they must die, is not observed).`,
      objectives: ["sp_objective_goto"],
      encs: [SEL],
      body: `sp_objective_goto.announce()
${SEL}.place_twist()
sleep_until(sp_objective_goto.reached())
sp_objective_goto.finish()`,
    },
    {
      name: "moon_m7_phase_selection_boss",
      region: "selection",
      short: "kill the boss (Crota)",
      comment: `the boss. One objective, kill (no trigger of its own), active in slice 80 (capture). The phase's Crota trigger (pt_crota, volume tv_crota) is declared and is what the script waits on: the objective is done a short time after the party has entered it. The oversoul squad (sp_specops_oversoul.sq_oversoul, the Soul of Crota of the objective's text; that it is him is read from the row name) is placed as the phase starts: one run of the live capture shows it already populated when the slice loads, before the wizards, and not changed until a few seconds after the last wizard is dead. He is placed with the temperament temper_combat_no_attack, which the recording takes off him 3.7 s after the last Waker (the four arena wizards) is dead; its dialogue and music cues follow 3 s later, the troopers come about 8 s after the wake, and about 50 s after it his only temperament is temper_crystal_turret_berserk (what triggers that is not known: the time is ours). Not written: the recording's control flag 16 on him (the verb is one of the raids'). Nothing in the rows we decoded makes him immune while bound: that is left to his own character (open). Once the party has entered the volume the arena squads of the bundle ${SEL} (the wizards, knights, thralls and the two minion troopers, placed together, and the troopers after the wake; ours: the capture does not serve them and their order and timing are not in the rows) are placed and, once they are dead, the oversoul squad is waited on too: it must have been reported alive and then dead. Stand-in (ours): he is not counted until the arena squads are dead. The bundle holds two AI objectives (obj_selection_m7 and obj_selection_m7_boss) and which squad belongs to which is not in the rows, so no squad is pointed at either. The arena volume is not written.`,
      objectives: ["sp_objective_kill"],
      trigs: ["pt_crota"],
      encs: [SEL],
      body: `sp_objective_kill.announce()
${SEL}.place_soul()
sleep_until(pt_crota.is_triggered())
${SEL}.begin_arena()
sleep_until(${SEL}.arena_cleared())
sp_objective_kill.finish()`,
    },
    {
      name: "moon_m7_phase_selection_final",
      region: "selection",
      short: "the end (inferred)",
      outro: true,
      comment: `the end of the mission. Inferred: the phase row has no objective and no other row; it is placed after the boss (one run of the live capture shows no phase after it). The phase waits a short time and completes the activity. The lifetime then ends the game after the results (30 follows the #506 scripts' usage, unverified).`,
      objectives: [],
      body: `sleep(3)  # ours
set_activity_complete()`,
    },
  ],
  encounters: [
    {
      bundle: LT,
      id: 0x52f0f353,
      header: `The launch tubes of the way to the selection: the bundle ${LT} (slice set 24; the FNV-1 of the name is the group id 0x52f0f353). Written, ours: the bowl, tube and floor squads (the sq_bowl_*, sq_tube_* and sq_floor_* rows, the members of the squad groups sqg_bowl, sqg_tube and sqg_floor), each group placed once a player enters its volume (pt_bowl with tv_bowl, pt_tube with tv_tube, pt_floor with tv_floor), the watch started, and the gates opened, by the first phase (the goto to the launch tubes), because the party walks these rooms while that goto is the active objective. Stand-in (ours): the volume of each room is the nearest thing to the trigger of the original's room, which is not in the rows; the capture does not serve the squads and their order is not in the rows. Not written: the bowl's cutter (sq_bowl_cutter with its pilot) and its control point paths, the squad groups themselves (the rows list no children), the door trigger, the inner floor and shake volumes, the kill volumes, the seeder prefab's objects and the tasks of the AI objective that no squad name matches.`,
      body(e) {
        e.trig("pt_bowl", "pt_tube", "pt_floor");
        const group = (g) => e.rows.bases(1, new RegExp(`^sq_${g}_`)).filter((n) => n !== "sq_bowl_cutter");
        return `def begin_tubes():
    sc_tubes.wake()

# Stand-in (ours): each group is placed when a player enters its volume; they are not waited on.
script sc_tubes():
    sleep_until(pt_bowl.is_triggered())
    ${e.P(...group("bowl"))}
    sleep_until(pt_tube.is_triggered())
    ${e.P(...group("tube"))}
    sleep_until(pt_floor.is_triggered())
    ${e.P(...group("floor"))}`;
      },
    },
    {
      bundle: SEL,
      header: `The selection chamber: the bundle ${SEL} (slice set 80). Written: the left and right twist troopers (sq_twist_left_trooper, sq_twist_right_trooper), the squads one run of the live capture serves. Written, ours (the capture serves none of them; the grouping is read from the row names): the arena squads (the four wizards with their major wizard actors, the four knights, thralls and troopers and the two minion troopers), placed together when the party enters the Crota volume, the troopers after the wake. Written: the oversoul prefab's squad (sp_specops_oversoul.sq_oversoul), placed as the boss phase starts (one run of the live capture shows it populated from the slice load) and waited on once the arena squads are dead (ours). His temperaments and wake follow one run of the live capture; whether he can be hurt while bound is open. Not written: the rest of the bundle (the twist knights and troopers, the hall's knights and troopers, the cave, the deck and its ogre, the boss objective obj_selection_m7_boss, the Crota thrall spawns, the flame sequences, the enforcers, the oversoul's crystal, darkness and cast objects, the triggers and monitors): one run of the live capture does not serve them and what places them is not in the rows.`,
      extraDecls: [`${W}_oversoul sp_specops_oversoul`, "encounter_handle bundle_995fbd7f"],
      body(e) {
        e.bools.push("arena_done = false");
        return `def place_twist():
    ${e.P("sq_twist_left_trooper", "sq_twist_right_trooper")}

def place_soul():
    sp_specops_oversoul.place_oversoul()

def begin_arena():
    sc_arena.wake()

# The arena squads and the oversoul (placed earlier, by place_soul()) are the fight (ours). The wake is 3.7 s after the last Waker in one run of the live
# capture: the shared wait already holds a count at 0 for 3 s before it says dead, so nothing is added. The later times are that run's, but for the berserk's.
script sc_arena():
    ${e.P(...ARENA_SQUADS.filter((n) => !TROOPERS.includes(n)))}
    sleep_until(squads_dead([${WAKERS.join(", ")}], []))
    sp_specops_oversoul.wake()
    sleep(3)
    bundle_995fbd7f.wake_cues()
    sleep(5)
    ${e.P(...TROOPERS)}
    sleep_until_timeout(sp_specops_oversoul.oversoul_dead(), 42)  # ours: 50 s after the wake; the trigger is not known
    if not sp_specops_oversoul.oversoul_dead():
        sp_specops_oversoul.go_berserk()
    sleep_until(sp_specops_oversoul.oversoul_dead())
    sleep(3)  # as with every other squad: a count of 0 must last, a client can report one while a body changes hands
    sleep_until(sp_specops_oversoul.oversoul_dead())
    sleep_until(squads_dead([${ARENA_SQUADS.join(", ")}], []))
    bundle_995fbd7f.stop_music()
    arena_done = true

def arena_cleared():
    return arena_done`;
      },
    },
    {
      bundle: "bundle_995fbd7f",
      id: 0x995fbd7f,
      extraDecls: ["sequence seq_dialog_selection_crystal", "sequence seq_music_selection"],
      header: `The selection's audio (bundle 0x995fbd7f): the dialogue and music one run of the live capture plays 3 s after the Soul of Crota wakes (the music's switch mask is 7 there; its start at that moment is ours), and the music's stop at the end of the kill objective.`,
      body(e) {
        return `def wake_cues():
    seq_dialog_selection_crystal.start()
    seq_music_selection.start()
    seq_music_selection.set_switch_mask(7)

def stop_music():
    seq_music_selection.stop()`;
      },
    },
    {
      bundle: STR,
      header: `Strength: the bundle ${STR} (slice set 88). Written: the first two exploders (sq_m7_exploder1 and sq_m7_exploder2), the squads one run of the live capture serves on the load of slice 88. Not written: the other four exploders, the shriekers, the wizard, the strength triggers and monitors: one run of the live capture does not serve them and what places them is not in the rows.`,
      body(e) {
        return `def place_exploders():
    ${e.P("sq_m7_exploder1", "sq_m7_exploder2")}`;
      },
    },
  ],
};

if (process.argv[1]?.endsWith("wakening.mjs")) console.log(JSON.stringify(build(spec)));
