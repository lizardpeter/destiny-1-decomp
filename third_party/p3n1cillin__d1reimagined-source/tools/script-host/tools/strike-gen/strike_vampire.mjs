// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Shadow Thief (world strike_vampire; activity 308 and the strike activities that name the same world). Its rows are those of
// the later version (strike_oyster, oyster.mjs) without the later additions, and the flow is that script's. Names and types are the
// content export's; order, delays and time limits are stand-ins, not seen in the game's data, and so is which squad takes which step.
import { READY, build } from "./build.mjs";
import { spent } from "./carry.mjs";
import { ownReadme } from "./own.mjs";

const W = "strike_vampire";
// No name was found for the three encounter bundles: each is a file named for its group id (ours).
const LT = "bundle_d733da5c";
const MT = "bundle_b4046ff3";
const MB = "bundle_9f24395b";

// stand-in: a phase's own doors are created and opened as the phase starts and never shut. In the first phase they stand (shut) before the
// wait for the players, so they are in the world when they open.
const doors = (...names) => ({
  decls: names.map((n) => ["object", n]),
  create: names.map((n) => `${n}.create()`).join("\n"),
  open: names.map((n) => `${n}.set_device_position(1)`).join("\n"),
  text: names.map((n) => `${n}.create()\n${n}.set_device_position(1)`).join("\n"),
});

function phase(name, region, short, comment, { objectives = [], decls = [], body, ...rest }, door) {
  return { name, region, short, comment, objectives, ...rest, decls: [...decls, ...(door?.decls ?? [])], body: !door ? body : body.startsWith(READY) ? body.replace(READY, () => `${door.create}\n${READY}\n${door.open}`) : `${door.text}\n${body}` };
}

const BAY = doors("bay_entrance_door_object", "bay_exit_door_object", "depot_entrance_door_object");

const spec = {
  world: W,
  phaseBundle: W,
  start: ["launchtubes", "phase_launchtubes_main"],
  pad: 24,
  generic: true,  // squads are pointed at their bundle's one objective though the encounters create objects
  rootComment: `The Shadow Thief (world strike_vampire; activity 308 and the strike activities that name the same world). The root starts nothing of its own: it declares the eight phase rows of its bundle in the order they are played. Written from the rows of the content export, in the order of the later version of the strike (strike_oyster); the order inside a phase and every delay are stand-ins.`,
  regionsComment: `The regions are the slice sets' own (FNV-1 of the names equals the region hashes: launchtubes is slice set 24, moonthrone 64, moonbay 56). A phase that holds no location row takes the moon bay's region (inferred from its name).`,
  phases: [
    phase("phase_launchtubes_main", "launchtubes", "the launch tubes: the gateway, the court and the bowl",
      `the launch tubes. The gateway's Hive at the start volume and the court at its volume; then "kill the bowl": the pods, the tube squads and the tube objective squads, done at the arena end volume once they are down. The phase ends at the volume that leaves the launch tubes. Its gates are opened as it starts (stand-in). One run of the live capture takes o_gate_intro and o_gate_blocker to position 1 as the bowl objective is announced (capture), and o_gate_exit and o_gate_exit_ketch later, with a report of a tube squad; all are opened at the start here.`,
      {
        objectives: ["kill_bowl_generic_objective"],
        encs: [LT],
        body: `${READY}
kill_bowl_generic_objective.announce()
${LT}.begin_gateway()
${LT}.begin_bowl()
sleep_until(${LT}.bowl_cleared())
kill_bowl_generic_objective.finish()
sleep_until(${LT}.exit_reached())`,
      }, doors("o_gate_intro", "o_gate_exit", "o_gate_exit_ketch", "o_gate_exit_screen", "o_gate_blocker")),
    phase("phase_moonthrone_main", "moonthrone", "the throne: to the ketch, the boss and his guard",
      `the moon throne. The crews fight from the start and advanced volumes; the teleporter's objects are placed with them. Then the ketch objective, done at its volume once the ships' crews are down, or at once when a player is at the ketch (the teleporter stands from the start; issue #952), and the boss, at the ketch volume or after 180 s.`,
      {
        objectives: ["ketch_trigger_volume_objective"],
        trigs: ["pt_to_moonthrone"],
        encs: [MT],
        body: `${MT}.arm_ketch()
sleep_until(pt_to_moonthrone.is_triggered() or ${MT}.ketch_reached())
${MT}.begin_guard()
ketch_trigger_volume_objective.announce()
# the teleporter stands from the start: a party already aboard the ketch is not held by the ground fights (ours)
sleep_until(${MT}.guard_cleared() or ${MT}.ketch_reached())
sleep_until(ketch_trigger_volume_objective.reached() and ${MT}.ships_cleared() or ${MT}.ketch_reached() or ${MT}.ketch_idle())
ketch_trigger_volume_objective.finish()
${MT}.begin_boss()
sleep_until(${MT}.boss_cleared())`,
      }),
    phase("phase_moonbay_eye", "moonbay", "the moon bay: to the eye, its guard and its boss",
      `the eye. Its squads fight from the eye start volume, then the exit dregs, then the eye's boss must fall.`,
      {
        objectives: ["eye_trigger_volume_objective"],
        encs: [MB],
        body: `eye_trigger_volume_objective.announce()
${MB}.begin_eye()
sleep_until(eye_trigger_volume_objective.reached())
eye_trigger_volume_objective.finish()
sleep_until(${MB}.eye_cleared())`,
      }),
    phase("phase_moonbay_pretank", "moonbay", "the moon bay: to the bay, the hall and the overlook",
      `the moon bay before the tank. The hall, the overlook's snipers and the bay's squads fight at their volumes. The bay and depot doors are opened as the phase starts (stand-in).`,
      {
        objectives: ["bay_trigger_volume_objective"],
        encs: [MB],
        body: `bay_trigger_volume_objective.announce()
${MB}.begin_bay()
sleep_until(bay_trigger_volume_objective.reached())
bay_trigger_volume_objective.finish()
sleep_until(${MB}.bay_cleared())`,
      }, BAY),
    phase("phase_moonbay_tank", "moonbay", "the moon bay: kill the tank",
      `the tank and its drop.`,
      {
        objectives: ["kill_tank_generic_objective"],
        encs: [MB],
        body: `kill_tank_generic_objective.announce()
${MB}.begin_tank()
sleep_until(${MB}.tank_cleared())
kill_tank_generic_objective.finish()`,
      }, doors("bay_entrance_door_object", "bay_exit_door_object")),
    phase("phase_moonbay_chase", "moonbay", "the moon bay: the chase to the depot",
      `the chase: its squads fight on the way to the depot.`,
      {
        objectives: ["depot_trigger_volume_objective"],
        encs: [MB],
        body: `depot_trigger_volume_objective.announce()
${MB}.begin_chase()
sleep_until(depot_trigger_volume_objective.reached())
depot_trigger_volume_objective.finish()
sleep_until(${MB}.chase_cleared())`,
      }, doors("depot_entrance_door_object")),
    phase("phase_moonbay_boss", "moonbay", "the moon bay: kill the bay's boss",
      `the boss fight: the escorts and the boss's tank at the boss volume, then the final boss.`,
      {
        objectives: ["kill_bay_generic_objective"],
        encs: [MB],
        body: `kill_bay_generic_objective.announce()
${MB}.begin_boss()
sleep_until(${MB}.boss_cleared())
kill_bay_generic_objective.finish()`,
      }, doors("depot_entrance_door_object")),
    phase("phase_moonbay_end", "moonbay", "the end of the strike",
      `the end of the strike. The bay's last dregs fight; the strike is complete when they are down.`,
      {
        outro: true,
        encs: [MB],
        body: `${MB}.begin_end()
sleep_until(${MB}.end_cleared())
sleep(3)
set_activity_complete()`,
      }),
  ],
  encounters: [
    {
      bundle: LT,
      id: 0xd733da5c,
      header: `The launch tubes: the encounter of phase_launchtubes_main, bundle 0xd733da5c (no name found). The gateway, the court, the tube and tube objective squads and the pods. The order and which squad belongs to which volume are ours.`,
      body(e) {
        e.bools.push("bowl_done = false");
        e.trig("pt_launchtubes_start01", "pt_court", "pt_descent", "pt_tube", "pt_objective", "pt_arena_end", "pt_exit_launchtubes");
        e.member("sq_gateway_hive_drop__pilot");
        return `def begin_gateway():
    sc_gateway.wake()

script sc_gateway():
    sleep_until(pt_launchtubes_start01.is_triggered())
    ${e.F("sq_gateway_hive_drop", "sq_gateway_turret", "sq_gateway_ranged01", "sq_gateway_thrall01", "sq_gateway_thrall02", "sq_gateway_hive_melee")}
    sleep_until(pt_court.is_triggered())
    ${e.F("sq_court_hive01")}

def begin_bowl():
    sc_bowl.wake()

script sc_bowl():
    sleep_until(pt_descent.is_triggered())
    ${e.F("sq_pod_boomer_acolytes", "sq_pod_knights", "sq_pod_wizard")}
    sleep_until(pt_tube.is_triggered())
    ${e.F("sq_tube_fallen01", "sq_tube_hive01")}
    sleep_until(pt_objective.is_triggered())
    ${e.F(/^sq_tube_obj_(hive0[123]|fallen0[12])$/)}
    sleep_until(pt_arena_end.is_triggered())
    bowl_done = true

def bowl_cleared():
    return bowl_done

def exit_reached():
    return pt_exit_launchtubes.is_triggered()`;
      },
    },
    {
      bundle: MT,
      id: 0xb4046ff3,
      header: `The moon throne: the encounter of phase_moonthrone_main, bundle 0xb4046ff3 (no name found). The captain's crew, the ships' crews and the boss. The teleporter's objects (o_teleporter_*) are created as the rows name them; whether that gets a player aboard the ketch is not known (issue #952). The non-combat boss and the dropship are not written.`,
      body(e) {
        e.bools.push("guard_done = false", "ships_done = false", "boss_done = false");
        e.trig("pt_start", "pt_player_advanced", "pt_ketch");
        e.member("sq_boss__boss");
        const tele = ["o_teleporter_destination", "o_teleporter_destination_1", "o_teleporter_destination_2", "o_teleporter_gravlift", "o_teleporter_phantom", "o_teleporter_illum"];
        e.obj(...tele);
        const crew = ["sq_captain", "sq_vandals_right", /^sq_sniper_(rock|back_left|back_right|teleporter_left|teleporter_right|far_right)$/, /^sq_vandal_sword_(left|right)$/, /^sq_dreg_major_(left|right)$/];
        const ships = [/^sq_ship_(left|right)_(melee|captain)$/, "sq_ship_left_snipers"];
        return `def begin_guard():
    ${tele.map((n) => `${n}.create()`).join("\n    ")}
    sc_guard.wake()

script sc_guard():
    sleep_until(pt_start.is_triggered())
    ${e.P(...crew)}
    sleep_until(${spent(e.D(...crew))})
    guard_done = true
    sleep_until(pt_player_advanced.is_triggered())
    ${e.P(...ships)}
    sleep_until(${spent(e.D(...ships))})
    ships_done = true

def guard_cleared():
    return guard_done

def ships_cleared():
    return ships_done

# armed as phase 2 begins, and not again: the party may be aboard before the boss is asked for
def arm_ketch():
    pt_ketch.reset()

def ketch_reached():
    return pt_ketch.is_triggered()

# ours: nothing changed for 180 s in the crews of the throne and the ships (a new squad of theirs is a change)
def ketch_idle():
    return ${e.D(...crew, ...ships).replace("squads_dead(", "fight_idle(")}

def begin_boss():
    sc_boss.wake()

script sc_boss():
    sleep_until_timeout(pt_ketch.is_triggered(), 180)  # open value: ours
    ${e.P("sq_boss")}
    wait_fall(sq_boss__boss)
    boss_done = true

def boss_cleared():
    return boss_done`;
      },
    },
    {
      bundle: MB,
      id: 0x9f24395b,
      header: `The moon bay: the encounter of the six moon-bay phases, bundle 0x9f24395b (no name found). The eye, the bay, the tank, the chase, the boss fight and the end dregs. The side door (o_side_door) is made with the eye and, as in the recording of the original, never ordered. The boss starts at its volume or after 180 s (ours), and the boss room's teleport of players (teleport_players_boss, ho_teleport_boss, of_teleport_boss) is armed then; when the game used it is not known. The order and which squad belongs to which phase are ours. Not written: the bubble shield, the anti-cheese objects and the tank's teleport.`,
      body(e) {
        e.bools.push("eye_done = false", "bay_done = false", "tank_done = false", "chase_done = false", "boss_done = false", "end_done = false");
        e.trig("pt_eye_start:tv_eye_start", "hall_player_trigger:hall_trigger_volume", "overlook_player_trigger:overlook_trigger_volume", "bay_player_trigger:bay_trigger_volume", "depot_player_trigger:depot_trigger_volume", "pt_boss_trigger:tv_boss_trigger");
        e.member("sq_eye_boss__boss");
        e.member("sq_tank__pilot");
        e.member("sq_boss_tank__boss");
        e.member("sq_boss_final__boss");
        e.obj("o_side_door", "teleport_players_boss");
        e.decl("hop_on", "ho_teleport_boss");
        e.decl("object_filter", "of_teleport_boss");
        const escorts = [/^sq_boss_(right_vandal|right_shank|right_capt|left_dreg|left_sniper|left_maj_shank|left_capt)$/];
        return `def begin_eye():
    o_side_door.create()  # never ordered in the recording of the original
    sc_eye.wake()

script sc_eye():
    sleep_until(pt_eye_start.is_triggered())
    ${e.F(/^sq_eye_(sword_vandal|capt_bouncer|snipers|shock_vandals|shanks|dagger_dregs|shank_bait)$/)}
    ${e.F("sq_eye_exit_dregs")}
    ${e.P("sq_eye_boss")}
    wait_fall(sq_eye_boss__boss)
    eye_done = true

def eye_cleared():
    return eye_done

def begin_bay():
    sc_bay.wake()

script sc_bay():
    sleep_until(hall_player_trigger.is_triggered())
    ${e.F(/^sq_(front_left_dreg|front_left_vandals|front_left_captain|captain_left_flank|mid_left_dreg|far_left_vandals|left_flank_vandals|maj_captain_left_flank)$/)}
    sleep_until(overlook_player_trigger.is_triggered())
    ${e.F(/^sq_(far_balcony_sniper_(left|center|right)|near_balcony_snipers)$/)}
    sleep_until(bay_player_trigger.is_triggered())
    ${e.F(/^sq_(front_right_vandals|front_right_captain|mid_right_vandals|mid_right_captain|far_right_dregs|far_suicide_shanks|near_suicide_shanks|panic_vandal_front|panic_vandal_back|exit_dregs|exit_shanks)$/)}
    bay_done = true

def bay_cleared():
    return bay_done

def begin_tank():
    sc_tank.wake()

script sc_tank():
    ${e.P("sq_tank", "sq_tank_drop")}
    wait_fall(sq_tank__pilot)
    tank_done = true

def tank_cleared():
    return tank_done

def begin_chase():
    sc_chase.wake()

script sc_chase():
    sleep_until(depot_player_trigger.is_triggered())
    ${e.F(/^sq_chase_(shanks|dregs|vandals)$/)}
    chase_done = true

def chase_cleared():
    return chase_done

def begin_boss():
    sc_boss.wake()

# the escorts and the boss's tank, then the final boss; then the escorts left
script sc_boss():
    sleep_until_timeout(pt_boss_trigger.is_triggered(), 180)  # ours: the arrival safety net
    for teleport in teleport_players_boss:
        teleport.create()
    ho_teleport_boss.set_filter(of_teleport_boss)
    ${e.P(...escorts, "sq_boss_tank")}
    wait_fall(sq_boss_tank__boss)
    ${e.P("sq_boss_final")}
    wait_fall(sq_boss_final__boss)
    sleep_until(${spent(e.D(...escorts))})
    boss_done = true

def boss_cleared():
    return boss_done

def begin_end():
    sc_end.wake()

script sc_end():
    ${e.P("sq_end_dregs")}
    sleep_until(${spent(e.D("sq_end_dregs"))})
    end_done = true

def end_cleared():
    return end_done`;
      },
    },
  ],
};

console.log(JSON.stringify(build(spec)));

ownReadme(W, "The Shadow Thief", "activity 308", "strike_vampire.mjs",
  "The order inside a phase, the doors' open times and\nevery time limit are stand-ins until a run of ours confirms them. Whether the teleporter gets a player aboard the ketch is not\nknown (issue #952): the ketch step waits for the ships' crews, or for a player at the ketch, and also goes on once nothing has changed in the crews' fights for 180 s. The boss's escorts and the last dregs, ended by a 60 s clock before, are waited for and also go on after 180 s without any change, so an idle fight of three minutes goes on: a stuck or unreachable enemy must not hold the strike. Not written: the dialogue, the non-combat boss, the dropships,\nthe bubble shield, the anti-cheese objects, a hard wipe.");
