# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_screw_dlc01\quest_screw_dlc01\bundle_b3127db4.es
#
# The entrance of the temple: the bundle 0xb3127db4 (slice set 88; no name found for it). Written:
# the four squads of it (the two entrance squads, the mid trooper squad and the mid anchor), in
# the order of the rows, and the two triggers of the bundle (pt_strength2 and pt_strength4, with
# volumes), declared and not waited on (what they gate is not known). Not written: the gate
# objects, the entrance and mid objectives and the other rows: nothing says what places them.

@activity_bundle(0xb3127db4)
bool entrance_done = false
bool mid_done = false
trigger_volume tv_strength2
player_trigger pt_strength2 bind(tv_strength2)
trigger_volume tv_strength4
player_trigger pt_strength4 bind(tv_strength4)
squad sq_strength_entrance
squad sq_strength_entrance2
squad sq_strength_mid_trooper
squad sq_strength_mid_anchor
object o_gate_rush
object o_gate_intro
object o_gate_selection
object o_gate_swords
object o_gate_swords_b

def arm_squad(sq):
    pass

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
    o_gate_rush.create()
    o_gate_rush.set_device_position(1)
    o_gate_intro.create()
    o_gate_intro.set_device_position(1)
    o_gate_selection.create()
    o_gate_selection.set_device_position(1)
    o_gate_swords.create()
    o_gate_swords.set_device_position(1)
    o_gate_swords_b.create()
    o_gate_swords_b.set_device_position(1)

def begin_entrance():
    sc_entrance.wake()

script sc_entrance():
    place_squads([sq_strength_entrance, sq_strength_entrance2], [])
    entrance_done = true

def entrance_cleared():
    return entrance_done

def begin_mid():
    sc_mid.wake()

script sc_mid():
    place_squads([sq_strength_mid_trooper, sq_strength_mid_anchor], [])
    mid_done = true

def mid_cleared():
    return mid_done
