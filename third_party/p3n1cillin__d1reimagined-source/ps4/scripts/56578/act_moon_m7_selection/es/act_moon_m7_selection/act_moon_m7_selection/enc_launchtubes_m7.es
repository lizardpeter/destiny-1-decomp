# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m7_selection\act_moon_m7_selection\enc_launchtubes_m7.es
#
# The launch tubes of the way to the selection: the bundle enc_launchtubes_m7 (slice set 24; the
# FNV-1 of the name is the group id 0x52f0f353). Written, ours: the bowl, tube and floor squads
# (the sq_bowl_*, sq_tube_* and sq_floor_* rows, the members of the squad groups sqg_bowl,
# sqg_tube and sqg_floor), each group placed once a player enters its volume (pt_bowl with
# tv_bowl, pt_tube with tv_tube, pt_floor with tv_floor), the watch started, and the gates opened,
# by the first phase (the goto to the launch tubes), because the party walks these rooms while
# that goto is the active objective. Stand-in (ours): the volume of each room is the nearest thing
# to the trigger of the original's room, which is not in the rows; the capture does not serve the
# squads and their order is not in the rows. Not written: the bowl's cutter (sq_bowl_cutter with
# its pilot) and its control point paths, the squad groups themselves (the rows list no children),
# the door trigger, the inner floor and shake volumes, the kill volumes, the seeder prefab's
# objects and the tasks of the AI objective that no squad name matches.

@activity_bundle(0x52f0f353)
trigger_volume tv_bowl
player_trigger pt_bowl bind(tv_bowl)
trigger_volume tv_tube
player_trigger pt_tube bind(tv_tube)
trigger_volume tv_floor
player_trigger pt_floor bind(tv_floor)
squad sq_bowl_wizard_a
squad sq_bowl_wizard_b
squad sq_bowl_knight
squad sq_bowl_trooper_a
squad sq_bowl_trooper_b
squad sq_bowl_trooper_c
objective obj_launchtubes_m7
squad sq_tube_knight_a
squad sq_tube_knight_b
squad sq_tube_ogre
squad sq_tube_trooper_a
squad sq_tube_trooper_b
squad sq_tube_trooper_c
squad sq_floor_knight_a
squad sq_floor_knight_b
squad sq_floor_knight_cleaver_a
squad sq_floor_knight_cleaver_b
squad sq_floor_trooper_a
squad sq_floor_trooper_b
squad sq_floor_trooper_c
squad sq_floor_trooper_d
squad sq_floor_wizard
squad sq_floor_thrall_a
squad sq_floor_thrall_b
squad sq_floor_thrall_c
object o_gate_intro
object o_gate_blocker
object o_gate_exit

def arm_squad(sq):
    sq.set_objective(obj_launchtubes_m7)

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

# stand-in (ours): opened when the area's objective starts; the trigger is not in the rows
def open_doors():
    o_gate_intro.create()
    o_gate_intro.set_device_position(1)
    o_gate_blocker.create()
    o_gate_blocker.set_device_position(1)
    o_gate_exit.create()
    o_gate_exit.set_device_position(1)

def begin_tubes():
    sc_tubes.wake()

# Stand-in (ours): each group is placed when a player enters its volume; they are not waited on.
script sc_tubes():
    pt_bowl.reset()
    sleep_until(pt_bowl.is_triggered())
    place_squads([sq_bowl_wizard_a, sq_bowl_wizard_b, sq_bowl_trooper_a, sq_bowl_trooper_b, sq_bowl_trooper_c], [])
    arm_squad(sq_bowl_knight)
    sq_bowl_knight.set_task("0x017298B3")  # ours (name match)
    sq_bowl_knight.place()
    pt_tube.reset()
    sleep_until(pt_tube.is_triggered())
    place_squads([sq_tube_knight_a, sq_tube_knight_b, sq_tube_trooper_a, sq_tube_trooper_b, sq_tube_trooper_c], [])
    arm_squad(sq_tube_ogre)
    sq_tube_ogre.set_task("0x5ED3A887")  # ours (name match)
    sq_tube_ogre.place()
    pt_floor.reset()
    sleep_until(pt_floor.is_triggered())
    place_squads([sq_floor_knight_a, sq_floor_knight_b, sq_floor_knight_cleaver_a, sq_floor_knight_cleaver_b, sq_floor_trooper_a, sq_floor_trooper_b, sq_floor_trooper_c, sq_floor_trooper_d, sq_floor_thrall_a, sq_floor_thrall_b, sq_floor_thrall_c], [])
    arm_squad(sq_floor_wizard)
    sq_floor_wizard.set_task("0x6C731ED9")  # ours (name match)
    sq_floor_wizard.place()
