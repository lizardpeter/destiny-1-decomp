# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m01_engineering\act_venus_m01_engineering\enc_entrance_m01.es
#
# Sequential gates are ours: the encounter's clearance rules are not in our data. We use the
# captured order, with march and middle for conflux and three defence groups for entrance (ours).
# Open value, ours: clouds still spawn but never gate. In one observation (session ending 0041),
# sq_cloud02 stayed alive at the middle wait. Ours: require 3 s at zero after a positive report to
# filter brief dips. Allow 60 s per placement for the first positive, including zero-only reports.
# Require a real defence fall to finish (ours, so silence alone cannot win). The 15 s limits
# (ours) only bound objective lines.
# The entrance: the bundle enc_entrance_m01 (slice set 64). Written: the Vex block prefab
# (pf_vex_block: an object and its filter), the target dummies and the squads one run of the live
# capture shows activate, in that order (the first cloud and the three marching squads, the middle
# snipers and goblins and the fifth cloud, the anchor, centre and second cloud, the defensive
# centre squads, the right and left ledge snipers and clouds, the defensive anchors and the fourth
# cloud), and the three monitors of the defensive front. The Vex block network object
# (o_vex_block_network_a) is made when the area first loads, as a recording of the original has it
# (recorded_area.mjs), so the conflux's model stands there before its prompt. Not written: the
# door hack prefab, the minotaur, the tier 2 anchors, the squad members, the marchers' control
# point paths, the spawn volumes and the action point, the squad groups (the rows list no
# children), the candy objects and the loot: one run of the live capture does not show them change
# and what places them is not in the rows.

@activity_bundle("enc_entrance_m01")
player_monitor pm_spawn02
player_monitor pm_top_left
player_monitor pm_top_right
object o_vex_block_network_a
squad sq_dummies
objective obj_entrance_m01
squad sq_cloud01
squad sq_march01
squad sq_march02
squad sq_march03
squad sq_mid_snipers
squad sq_mid_goblins
squad sq_cloud05
squad sq_anchor
squad sq_center01
squad sq_cloud02
squad sq_def_center01
squad sq_def_center02
squad sq_right_ledge_sniper
squad sq_cloud03
squad sq_right_ledge_cloud
squad sq_left_ledge_sniper
squad sq_left_ledge_cloud
squad sq_def_anchor01
squad sq_def_anchor02
squad sq_cloud04
act_venus_m01_engineering_interact pf_vex_block
static_array<object, 15> candy_dynamic_objects

def arm_squad(sq):
    sq.set_objective(obj_entrance_m01)

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

def arrays_dead(groups):
    for group in groups:
        for sq in group:
            if sq.alive_count() > 0:
                return false
    return true

def squads_dead(squads, groups):
    return group_dead(squads) and arrays_dead(groups)

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

def arm_block():
    pf_vex_block.arm()
    pf_vex_block._object.set_device_position(0.1)  # it stands at 0.1 until it is used

def block_used():
    return pf_vex_block.used()

def block_disarm():
    pf_vex_block.disarm()
    pf_vex_block.scan(0.1, 7)
    sc_conflux_gone.wake()

# one recording: the conflux goes about 0.8 s after the use
script sc_conflux_gone():
    sleep(0.8)
    o_vex_block_network_a.set_device_position(0)

def begin_dummies():
    place_squads([sq_dummies], [])

def place_march1():
    arm_squad(sq_cloud01)
    sq_cloud01.set_task("0x467E1EA9")  # ours (name match)
    sq_cloud01.place()
    arm_squad(sq_march01)
    sq_march01.set_task("0xE32043F4")  # ours (name match)
    sq_march01.place()

def place_march2():
    arm_squad(sq_march02)
    sq_march02.set_task("0xE32043F4")  # ours (name match)
    sq_march02.place()

def place_march3():
    arm_squad(sq_march03)
    sq_march03.set_task("0xE32043F4")  # ours (name match)
    sq_march03.place()

def place_middle():
    arm_squad(sq_mid_snipers)
    sq_mid_snipers.set_task("0x23AC25CE")  # ours (name match)
    sq_mid_snipers.place()
    arm_squad(sq_mid_goblins)
    sq_mid_goblins.set_task("0x9ABA5A6D")  # ours (name match)
    sq_mid_goblins.place()
    arm_squad(sq_cloud05)
    sq_cloud05.set_task("0x467E1EA9")  # ours (name match)
    sq_cloud05.place()
    arm_squad(sq_anchor)
    sq_anchor.set_task("0x92137622")  # ours (name match)
    sq_anchor.place()
    arm_squad(sq_center01)
    sq_center01.set_task("0x18E267F1")  # ours (name match)
    sq_center01.place()
    arm_squad(sq_cloud02)
    sq_cloud02.set_task("0x467E1EA9")  # ours (name match)
    sq_cloud02.place()

def place_right():
    arm_squad(sq_def_center01)
    sq_def_center01.set_task("0xCE91FA0C")  # ours (name match)
    sq_def_center01.place()
    arm_squad(sq_def_center02)
    sq_def_center02.set_task("0xE19FB2F8")  # ours (name match)
    sq_def_center02.place()
    arm_squad(sq_right_ledge_sniper)
    sq_right_ledge_sniper.set_task("0x1C116117")  # ours (name match)
    sq_right_ledge_sniper.place()
    arm_squad(sq_cloud03)
    sq_cloud03.set_task("0x467E1EA9")  # ours (name match)
    sq_cloud03.place()
    arm_squad(sq_right_ledge_cloud)
    sq_right_ledge_cloud.set_task("0x467E1EA9")  # ours (name match)
    sq_right_ledge_cloud.place()

def place_left():
    arm_squad(sq_left_ledge_sniper)
    sq_left_ledge_sniper.set_task("0xE150238E")  # ours (name match)
    sq_left_ledge_sniper.place()
    arm_squad(sq_left_ledge_cloud)
    sq_left_ledge_cloud.set_task("0x467E1EA9")  # ours (name match)
    sq_left_ledge_cloud.place()

def place_anchors():
    arm_squad(sq_def_anchor01)
    sq_def_anchor01.set_task("0x2F6F76C2")  # ours (name match)
    sq_def_anchor01.place()
    arm_squad(sq_def_anchor02)
    sq_def_anchor02.set_task("0x2F6F76C2")  # ours (name match)
    sq_def_anchor02.place()
    arm_squad(sq_cloud04)
    sq_cloud04.set_task("0x467E1EA9")  # ours (name match)
    sq_cloud04.place()

# Every player of the party has been here (with one player: it has been here).
def passed():
    return sq_dummies.area_passed()

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[10].create()
    candy_dynamic_objects[11].create()
    candy_dynamic_objects[12].create()
    candy_dynamic_objects[13].create()
    candy_dynamic_objects[14].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[6].create()
    candy_dynamic_objects[7].create()
    candy_dynamic_objects[8].create()
    candy_dynamic_objects[9].create()
    o_vex_block_network_a.snap_device_position(1)
    o_vex_block_network_a.create()

@startup()
script sc_area():
    make_area()
