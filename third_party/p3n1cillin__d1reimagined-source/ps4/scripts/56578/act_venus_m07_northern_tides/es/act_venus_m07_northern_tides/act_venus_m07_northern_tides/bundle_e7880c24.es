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
static_array<object, 7> candy_dynamic_objects
object o_vex_network_block_a
encounter_handle bundle_3854b365  # recorded sequences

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
    if pf_vex_node01.used():
        sc_node_scan.wake()

# The Ghost's scan: recordings of the original order only the node's 1.
script sc_node_scan():
    sleep(6)  # ours: the scan's length is not observed
    pf_vex_node01._object.set_device_position(1)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[6].create()
    o_vex_network_block_a.snap_device_position(1)
    o_vex_network_block_a.create()

@startup()
script sc_area():
    make_area()

# recorded sequences (tools/strike-gen/sequences.tsv)
@startup()
script seq_cue_1():
    sleep_until(pf_vex_node01.used())
    sleep(1.3)
    bundle_3854b365.md_vn07_010_40.cue_start()
# end of recorded sequences
