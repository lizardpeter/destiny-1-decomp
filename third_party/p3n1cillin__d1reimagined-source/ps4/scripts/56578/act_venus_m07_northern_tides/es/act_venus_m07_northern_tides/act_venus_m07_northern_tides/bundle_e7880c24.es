# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m07_northern_tides\act_venus_m07_northern_tides\bundle_e7880c24.es
#
# The complex ambient: the bundle 0xe7880c24 (no name found for it). Written: the Vex node of the
# scan phase (pf_vex_node01: an object and its filter), armed as the scan objective comes up and
# used by a player (ours: the activity-flag filter form, bound as the conflux's is). Not written:
# the rest of the ambient.

@activity_bundle(0xe7880c24)
act_venus_m07_northern_tides_interact pf_vex_node01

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

def arm_node():
    pf_vex_node01.arm()

def node_used():
    return pf_vex_node01.used()

def node_disarm():
    pf_vex_node01.disarm()
