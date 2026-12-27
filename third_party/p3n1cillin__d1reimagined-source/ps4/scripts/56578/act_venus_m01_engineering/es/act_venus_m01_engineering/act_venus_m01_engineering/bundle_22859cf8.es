# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m01_engineering\act_venus_m01_engineering\bundle_22859cf8.es
#
# The shattered coast sensors: the bundle 0x22859cf8 (slice set 160; no name found for it).
# Written: the two sensor terminals (pf_sensor01 and pf_sensor02: an object and its filter each,
# the same pair as the conflux's pf_vex_block), armed as each sensor objective is announced and
# used by a player (ours: the activity-flag filter form the activity host can encode, bound as the
# conflux's is), and the two sensor cages (o_m1_sensor_cage_a and _b), made as the first sensor is
# armed and opened after their sensor's scan. Not written: the patrol beacons, the simple_* and
# dropship_* rows and the rest: one run of the live capture does not show them change.

@activity_bundle(0x22859cf8)
object o_m1_sensor_cage_a
object o_m1_sensor_cage_b
act_venus_m01_engineering_interact pf_sensor01
act_venus_m01_engineering_interact pf_sensor02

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

def arm_sensor01():
    o_m1_sensor_cage_a.create()  # both cages stand shut until their sensor's scan is done
    o_m1_sensor_cage_b.create()
    pf_sensor01.arm()

def sensor01_used():
    return pf_sensor01.used()

def sensor01_disarm():
    pf_sensor01.disarm()

def sensor01_scan():
    pf_sensor01.scan_standing(0.3, 18)

def open_cage_a():
    o_m1_sensor_cage_a.set_device_position(1)

def arm_sensor02():
    pf_sensor02.arm()

def sensor02_used():
    return pf_sensor02.used()

def sensor02_disarm():
    pf_sensor02.disarm()

def sensor02_scan():
    pf_sensor02.scan_standing(0.3, 11)

def open_cage_b():
    o_m1_sensor_cage_b.set_device_position(1)
