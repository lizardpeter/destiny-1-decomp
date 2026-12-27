# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m2_dome_c\act_cosmo_m2_dome_c\bundle_96268dc5.es
#
# The dry sea: in the bundle 0x96268dc5 (no name found for it; the capture serves it from an area
# host, and the bundle is in this world's export). Written: the two antenna cages
# (o_m02_antenna1_cage, o_m02_antenna2_cage), created as obj_m2_o2b starts (ours), and the o2b
# placement's two arrays (obj_m2_o2b_placement, its objects and filters), armed with them; each
# amplifier's use runs its scan and opens its cage (which array is which cage is read from their
# places and the recorded order). Not written: the rest of the bundle, which the capture does not
# tie to this mission's phases. Authored from the row names.

@activity_bundle(0x96268dc5)
bool began = false
object o_m02_antenna1_cage
object o_m02_antenna2_cage
act_cosmo_m2_dome_c_interact_pair obj_m2_o2b_placement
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

def restore_shore():
    if not began:
        place_cages()
        obj_m2_o2b_placement._objects[0].create()
        obj_m2_o2b_placement._objects[0].set_device_position(1)
        obj_m2_o2b_placement._objects[1].create()
        obj_m2_o2b_placement._objects[1].set_device_position(1)
        o_m02_antenna1_cage.set_device_position(1)
        o_m02_antenna2_cage.set_device_position(1)

def place_cages():
    o_m02_antenna1_cage.create()
    o_m02_antenna2_cage.create()

def arm_arrays():
    began = true
    obj_m2_o2b_placement.arm()
    sc_array0.wake()
    sc_array1.wake()

script sc_array0():
    sleep_until(obj_m2_o2b_placement.used_first())
    obj_m2_o2b_placement.disarm_used()
    obj_m2_o2b_placement._objects[0].set_device_position(0.1)
    sleep(9)  # open value: one run of the live capture
    obj_m2_o2b_placement._objects[0].set_device_position(1)
    o_m02_antenna1_cage.set_device_position(1)

script sc_array1():
    sleep_until(obj_m2_o2b_placement.used_second())
    obj_m2_o2b_placement.disarm_used()
    obj_m2_o2b_placement._objects[1].set_device_position(0.1)
    sleep(9)  # open value: one run of the live capture
    obj_m2_o2b_placement._objects[1].set_device_position(1)
    o_m02_antenna2_cage.set_device_position(1)

def marked_array_used():
    return obj_m2_o2b_placement.used_first()

def one_array_used():
    return obj_m2_o2b_placement.one_used()

def arrays_used():
    return obj_m2_o2b_placement.used()

def disarm_arrays():
    obj_m2_o2b_placement.disarm()

# Every player of the party has been here (with one player: it has been here).
def passed():
    return o_m02_antenna1_cage.area_passed()

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[7].create()
    candy_dynamic_objects[8].create()

@startup()
script sc_area():
    make_area()
