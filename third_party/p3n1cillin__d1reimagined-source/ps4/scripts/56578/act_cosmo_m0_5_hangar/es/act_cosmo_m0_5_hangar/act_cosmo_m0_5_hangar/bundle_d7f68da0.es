# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m0_5_hangar\act_cosmo_m0_5_hangar\bundle_d7f68da0.es
#
# The crash and beacon interactions use the placements and filters served by the public Steppes
# instance. The mission arms each in turn.

@activity_bundle(0xd7f68da0)
object o_m0_5_map_marker
act_cosmo_m0_5_hangar_interact obj_placement_m0_5_o1
act_cosmo_m0_5_hangar_interact obj_placement_m0_5_o2
static_array<object, 10> candy_dynamic_objects

def place_group(squads):
    for sq in squads:
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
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

def arm_first():
    obj_placement_m0_5_o1.arm()

def first_used():
    return obj_placement_m0_5_o1.used()

def disarm_first():
    obj_placement_m0_5_o1.disarm()
    sc_first_console.wake()

# The console's own position ends its use: 1 releases the player's Ghost, without which the next console
# cannot be used. Positions and times after the use: the Restoration capture.
script sc_first_console():
    sleep(28.5)
    obj_placement_m0_5_o1._object.set_device_position(1)
    sleep(8)
    obj_placement_m0_5_o1._object.set_device_position(0)

def arm_second():
    obj_placement_m0_5_o2.arm()

def second_used():
    return obj_placement_m0_5_o2.used()

def disarm_second():
    obj_placement_m0_5_o2.disarm()
    # The live server sends the map marker only after the second scan (Restoration capture, 1 s after the use).
    o_m0_5_map_marker.create()
    sc_second_console.wake()

script sc_second_console():
    sleep(1.1)
    obj_placement_m0_5_o2._object.set_device_position(0.1)
    sleep(9.5)
    obj_placement_m0_5_o2._object.set_device_position(1)
    sleep(15)
    obj_placement_m0_5_o2._object.set_device_position(0)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[6].create()
    candy_dynamic_objects[7].create()
    candy_dynamic_objects[8].create()
    candy_dynamic_objects[9].create()

@startup()
script sc_area():
    make_area()
