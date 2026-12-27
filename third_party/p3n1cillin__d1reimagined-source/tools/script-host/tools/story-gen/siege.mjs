// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
import { READY, build } from "../strike-gen/build.mjs";
import { spent } from "../strike-gen/carry.mjs";

export const W = "act_cosmo_m6_rasputin";
const HALL = "enc_rasputin_m6_hall";
const BOSS = "enc_rasputin_m6";
// No name was found for the two road bundles: each is a file named for its group id (ours).
const TANK = "bundle_51f665ba";
const ROAD = "bundle_6071a5f0";
const BUNKER = "bundle_bc9a36c7"; // the bunker door's own bundle (slice set 144), no name found either
const S48 = "0x6AA103C6"; // the region hash of slice set 48, a public slice whose name was not found
const S144 = "0xB909C7B2"; // the region hash of slice set 144, a public slice whose name was not found

// The boss fight's squads, in the order one recording of the original places them.
const THRALL = ["sq_minions_init_thrall", "sq_minions_init_thrall_1", "sq_minions_init_thrall_2", "sq_minions_init_thrall_4"];
const minions = (names) => names.split(" ").map((n) => `sq_minions_${n}`);
const WAVE1 = minions("wizard3 a3 b3 c3 d3 a3_1 c3_1");
const WAVE2 = minions("wizard2 wizard4 a2 a4 b2 b4 c2 c4 d2 d4 a2_1 a4_1 c2_1 c4_1");
const OGRE_ADDS = [0, 1, 2, 3, 4, 5, 6].map((n) => `sq_ogre_minions_r${n}`);
// Each squad's task in the bundle's two AI objectives: the FNV-1 of the task's name is omnigul, omnigul_watch, minions, ogre and
// right (name match, ours).
const orders = (n) => {
  if (n === "sq_omnigul") return ["obj_rasputin_m6", "0x12D2AD5E"];
  if (n === "sq_omnigul_watch") return ["obj_rasputin_m6", "0x43AB5FF2"];
  if (n.startsWith("sq_minions_")) return ["obj_rasputin_m6", "0xDC2B158A"];
  if (n === "sq_boss") return ["obj_rasputin_ogre", "0xCE573CC0"];
  if (n.startsWith("sq_ogre_minions_")) return ["obj_rasputin_ogre", "0xE816F049"];
  return null;
};

export const spec = {
  world: W,
  phaseBundle: W,
  start: [S48, "phase_rasputin_vendor_main"],
  pad: 28,
  encountersComment: `The encounters are the mission's own bundles. Two have a name (the FNV-1 of the file name is the bundle's group id; the names were recovered by hashing candidates against the export's group ids, see the README); the two road bundles have none and are files named for their group id.`,
  rootComment: `Siege of the Warmind (world ${W}; activity 209 and the activities that name the same world). The root starts nothing of its own: it declares the four phase rows of its bundle (named ${W}: the FNV-1 of that name is the bundle's group id) in the order they are played, and each phase is the mission file beside it. Authored for this project from the rows of the content export; the start slice, the objective order and the slice sequence come from one run of the live capture (Xbox 360, build 51539) of this same world (provenance label capture); the place of the last phase (phase_rasputin_final) is inferred; the flow inside a phase is read from row names and is ours or inferred wherever it says so. It is not Bungie's script (see the README beside the scripts). The bundle lists the phases in no order. The mission's dialogue and music sequences, its cinematics and checkpoints are not written.`,
  regionsComment: `The regions are the slice sets' own (FNV-1 of the names equals the region hashes: rasputin is slice set 136). The three public slices of the walk (sets 48, 88 and 144) have no name found: they are written by their region hash. One run of the live capture (Xbox 360, build 51539; label capture) shows the party start in slice 48 and move 48, 88, 144, 136. The first phase plays in the start slice, the intro in 144 and the boss and the last phase in rasputin (136); a goto objective is done after the party enters its destination slice (the first goto completes around the entry to 144, the intro's goto is active in 144 and then 136). The capture is of one run: it gives the order and the slices, not timings, and no timing is taken from it.`,
  phases: [
    {
      name: "phase_rasputin_vendor_main",
      region: S48,
      short: "goto the vendor (the start)",
      comment: `the start, so once the party is ready the activity goes live here. One objective (goto, a volume with its own trigger, active in the start slice 48 and done around the entry to slice 144, capture). The tank and the dropship tank of the road bundle and the Fallen and Hive squads of the second road bundle are served by the capture until slice 136 loads: the script places them as the objective starts (ours; which one comes where, and whether they must die, is not observed).`,
      objectives: ["sp_objective_goto"],
      encs: [TANK, ROAD],
      body: `${READY}
sp_objective_goto.announce()
${TANK}.place_tank()
${ROAD}.place_road()
sleep_until(sp_objective_goto.reached())
sp_objective_goto.finish()`,
    },
    {
      name: "phase_rasputin_intro",
      region: S144,
      short: "goto the terminal, the hall",
      comment: `the way to the hall. One objective (goto the terminal: a volume with its own trigger, active in slice 144 and then 136, capture). The two hall troopers (the hall bundle's sq_hall_trooper_a and sq_hall_trooper_b) are the squads one run of the live capture serves; they are placed as the objective starts (ours; whether they must die is not observed). The phase's own hive volume and trigger (pt_hive) are declared; the nav point and the rest of the hall bundle (knights, thralls, the control room squads, the core door) are not written.`,
      objectives: ["sp_objective_goto_terminal"],
      trigs: ["pt_hive"],
      encs: [HALL, BUNKER],
      body: `sp_objective_goto_terminal.announce()
${HALL}.place_hall()
sleep_until(sp_objective_goto_terminal.reached())
sp_objective_goto_terminal.finish()`,
    },
    {
      name: "phase_rasputin_boss",
      region: "rasputin",
      short: "kill the boss",
      comment: `the boss. One objective, kill (no trigger rows; sparse frames in the capture, which shows slice 136 for it). The fight is in the boss bundle, as one recording of the original has it: Omnigul shows herself and leaves, watches from above where she cannot be hurt, two waves of Hive come, then the Ultra Ogre (sq_boss) is the boss and the objective is done once he is dead. Neither of her squads is waited on.`,
      objectives: ["sp_objective_kill"],
      decls: [["location", "rasputin"]],
      encs: [BOSS],
      body: `sp_objective_kill.announce()
${BOSS}.begin_boss()
sleep_until(${BOSS}.boss_cleared())
sp_objective_kill.finish()`,
    },
    {
      name: "phase_rasputin_final",
      region: "rasputin",
      short: "the end (inferred)",
      outro: true,
      comment: `the end of the mission. Inferred: the bundle has this fourth phase row with a goto objective (sp_objective_goto_terminal, trigger pt_end) that the capture NEVER shows; the activity completes after the boss phase in that run with no such objective. The script therefore announces no objective here: the phase starts after the boss, waits a short time and completes the activity. Whether the objective exists in play, and what it needs, is open. The lifetime then ends the game after the results (30 follows the #506 scripts' usage, unverified).`,
      objectives: [],
      body: `sleep(3)  # ours
set_activity_complete()`,
    },
  ],
  encounters: [
    {
      bundle: HALL,
      header: `The hall: the bundle ${HALL} (slice set 136, the hall of the core door). Written: the two hall troopers (sq_hall_trooper_a and sq_hall_trooper_b), the squads one run of the live capture serves. Not written: the other squads (the hall's knights and thralls, the control room's knight, thralls and troopers), the core door (o_door_core) and its monitor, the announce sequence, the hall triggers (pt_hall, pt_hall_mid, pt_control, pt_core, pt_control_entrance) and the encounter's objective: one run of the live capture does not show them, and what places them is not in the rows.`,
      body(e) {
        return `def place_hall():
    ${e.P("sq_hall_trooper_a", "sq_hall_trooper_b")}`;
      },
    },
    {
      bundle: BOSS,
      orders,
      header: `The boss: the bundle ${BOSS} (slice set 136). Written, in the order one recording of the original has it: Omnigul (sq_omnigul) with the first thrall; she leaves; she comes back higher up (sq_omnigul_watch) in the filter of_omnigul_invulnerable with the hop-on ho_invulnerable on; two waves of minions; the Ultra Ogre (sq_boss) with sq_ogre_minions_r0 to r6; his death ends the fight, and she and what is left go. Ours: she leaves at half health (0.5) or 12 s after her placement, the pauses between the steps (rounded from that one recording), the filter being set before she is placed (the recording has it about 5 s after), the next wave coming after 180 s at most if one cannot be finished, the tasks (name match) and what is killed at the end. No clock ends the fight. Not written: the squads the recording does not place (sq_minions_init_thrall_3 and _5, the waves' wizard0, 1 and 5 and their a0, a1, a5 sets, sq_ogre_minions_l0 to l6, the enforcers sq_rasputin_enforcer01 and 02), the spawn objects, the laugh and announce sequences and the vestige prefab.`,
      body(e) {
        e.bools.push("boss_done = false");
        e.member("sq_omnigul__wizard");
        e.decl("object_filter", "of_omnigul_invulnerable");
        e.decl("hop_on", "ho_invulnerable");
        const leave = "sq_omnigul__wizard.get_health_fraction() <= 0.5";
        const adds = [...THRALL, ...WAVE1, ...WAVE2, ...OGRE_ADDS];
        return `def begin_boss():
    sc_boss.wake()

script sc_boss():
    ${e.P("sq_omnigul")}
    # she leaves at half health or 12 s after her placement, whichever comes first (ours); killed first, the fight goes on the same
    sleep_until_timeout(${leave}, 7)
    ${e.P(...THRALL)}
    sleep_until_timeout(${leave}, 5)
    sq_omnigul.remove()
    sleep(6)  # ours
    of_omnigul_invulnerable.clear()
    of_omnigul_invulnerable.add(sq_omnigul_watch)
    ho_invulnerable.set_filter(of_omnigul_invulnerable)
    ${e.P("sq_omnigul_watch")}
    sleep(13)  # ours
    ${e.P(...WAVE1)}
    sleep_until(${spent(e.D(...WAVE1))})  # ours: the next wave comes once this one is down, or idle
    ${e.P(...WAVE2)}
    sleep_until(${spent(e.D(...WAVE2))})  # ours: the same
    ${e.P("sq_boss")}
${OGRE_ADDS.map((n, i) => `    sleep(${i ? 3 : 9})  # ours\n    ${e.P(n)}`).join("\n")}
    sleep_until(${e.D("sq_boss")})
    ho_invulnerable.clear_filter()
    sq_omnigul_watch.remove()
    for sq in ${e.list(adds)}:
        sq.kill()
    boss_done = true

def boss_cleared():
    return boss_done`;
      },
    },
    {
      bundle: BUNKER,
      id: 0xbc9a36c7,
      header: `The bunker door: the bundle 0xbc9a36c7 (slice set 144; no name found for it). Written: the door (o_door), shut until phase_rasputin_intro and opened as that phase's objective starts. One run of the live capture moves it to 1 as the phase begins. Not written: the bundle's door placement (sp_placement_door).`,
      body() {
        return "";
      },
    },
    {
      bundle: TANK,
      id: 0x51f665ba,
      header: `The road's tank: the encounter of phase_rasputin_vendor_main, in the bundle 0x51f665ba (no name found for it). Written: the tank (sq_tank, member __tank) and the dropship tank (sq_dropship_tank, member __dropship), the two squads one run of the live capture serves until slice 136 loads. Not written: the ambient squad objectives and monitors, the skiff passenger and the skiff, the placed object. Authored from the row names.`,
      body(e) {
        e.member("sq_tank__tank");
        e.member("sq_dropship_tank__dropship");
        return `def place_tank():
    ${e.P("sq_tank", "sq_dropship_tank")}`;
      },
    },
    {
      bundle: ROAD,
      id: 0x6071a5f0,
      header: `The road's Fallen and Hive: the encounter of phase_rasputin_vendor_main, in the bundle 0x6071a5f0 (no name found for it). Written: the Fallen road squad (sq_fallen_road01) and the Hive road squad (sq_hive_road01), the two squads one run of the live capture serves until slice 136 loads. Not written: the Hive sea squads, the small cave ambient, the shore door device and the monitors. Authored from the row names.`,
      body(e) {
        return `def place_road():
    ${e.P("sq_fallen_road01", "sq_hive_road01")}`;
      },
    },
  ],
};

if (process.argv[1]?.endsWith("siege.mjs")) console.log(JSON.stringify(build(spec)));
