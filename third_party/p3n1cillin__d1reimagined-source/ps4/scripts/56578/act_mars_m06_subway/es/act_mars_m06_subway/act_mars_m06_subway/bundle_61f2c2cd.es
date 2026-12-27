# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_mars_m06_subway\act_mars_m06_subway\bundle_61f2c2cd.es
#
# The battleground: the bundle 0x61f2c2cd (slice set 8). Written: the console's placement only, an
# object with its filter. The script offers it and waits for its use, 180 s at most (ours), so an
# unreported use never stops the mission. That the console is this objective's is read from the
# identifier its object shares with the objective's own object (rows).

@activity_bundle(0x61f2c2cd)
act_mars_m06_subway_interact pf_placement_m06_interact
static_array<object, 10> can_dynamics
object o_vex_block_network_a
encounter_handle bundle_04e6ac69  # recorded sequences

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

def arm_console():
    pf_placement_m06_interact.arm()

def console_used():
    return pf_placement_m06_interact.used()

def disarm_console():
    pf_placement_m06_interact.disarm()
    if pf_placement_m06_interact.used():
        pf_placement_m06_interact.scan(0.1, 6)
        sc_conflux_gone.wake()

# one recording: the conflux goes about 0.8 s after the use
script sc_conflux_gone():
    sleep(0.8)
    o_vex_block_network_a.set_device_position(0)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    can_dynamics[0].create()
    can_dynamics[1].create()
    can_dynamics[2].create()
    can_dynamics[3].create()
    can_dynamics[4].create()
    can_dynamics[5].create()
    can_dynamics[6].create()
    can_dynamics[7].create()
    can_dynamics[8].create()
    can_dynamics[9].create()
    o_vex_block_network_a.snap_device_position(1)
    o_vex_block_network_a.create()

@startup()
script sc_area():
    make_area()

# recorded sequences (tools/strike-gen/sequences.tsv)
@startup()
script seq_cue_1():
    sleep_until(pf_placement_m06_interact.used())
    sleep(1.6)
    bundle_04e6ac69.seq_d_bg_obj_s01.cue_start()
# end of recorded sequences
