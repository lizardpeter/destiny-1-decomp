# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m5_strength\act_moon_m5_strength\bundle_bb01bfea.es
#
# The Hellmouth: the bundle 0xbb01bfea (no name found for it). Written: the two scan points
# (obj_m5_multi_placement, its objects and filters) and the crack objects at the same places
# (o_fissure_ghost_a and _b; made with the scan points, ours). Not written: the ambient squads,
# monitors and volumes of the bundle.

@activity_bundle(0xbb01bfea)
object o_fissure_ghost_a
object o_fissure_ghost_b
act_moon_m5_strength_interact_pair obj_m5_multi_placement
static_array<object, 10> dynamics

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

def arm_scans():
    o_fissure_ghost_a.create()
    o_fissure_ghost_b.create()
    obj_m5_multi_placement.arm()
    sc_scan0.wake()
    sc_scan1.wake()

script sc_scan0():
    sleep_until(obj_m5_multi_placement.used_first())
    obj_m5_multi_placement.disarm_used()
    obj_m5_multi_placement._objects[0].set_device_position(1)

script sc_scan1():
    sleep_until(obj_m5_multi_placement.used_second())
    obj_m5_multi_placement.disarm_used()
    obj_m5_multi_placement._objects[1].set_device_position(1)

def one_scanned():
    return obj_m5_multi_placement.one_used()

def both_scanned():
    return obj_m5_multi_placement.used()

def end_scans():
    obj_m5_multi_placement.disarm()
    sc_reset.wake()

script sc_reset():
    sleep(1)  # open value: from one capture run
    if obj_m5_multi_placement.used():
        obj_m5_multi_placement._objects[0].set_device_position(0)
        obj_m5_multi_placement._objects[1].set_device_position(0)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    dynamics[0].create()
    dynamics[1].create()
    dynamics[2].create()
    dynamics[3].create()
    dynamics[4].create()
    dynamics[5].create()
    dynamics[6].create()
    dynamics[7].create()
    dynamics[8].create()
    dynamics[9].create()

@startup()
script sc_area():
    make_area()
