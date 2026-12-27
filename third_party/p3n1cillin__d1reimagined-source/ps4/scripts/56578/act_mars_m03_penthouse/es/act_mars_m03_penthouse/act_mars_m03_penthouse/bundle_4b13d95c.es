# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_mars_m03_penthouse\act_mars_m03_penthouse\bundle_4b13d95c.es
#
# Downtown: the bundle 0x4b13d95c (slice set 48). Written: the console's placement only, an object
# with its filter. The script offers it and waits for its use, 180 s at most (ours), so an
# unreported use never stops the mission. That the console is this objective's is read from the
# identifier its object shares with the objective's own object (rows).

@activity_bundle(0x4b13d95c)
act_mars_m03_penthouse_interact pf_placement_m03_button
static_array<object, 10> candy_dynamic_objects
encounter_handle bundle_c588d132  # recorded sequences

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
    pf_placement_m03_button.arm()

def console_used():
    return pf_placement_m03_button.used()

def disarm_console():
    pf_placement_m03_button.disarm()
    if pf_placement_m03_button.used():
        pf_placement_m03_button.scan(0.89, 6)

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return pf_placement_m03_button._object.area_entered()

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[6].create()
    candy_dynamic_objects[9].create()

@startup()
script sc_area():
    make_area()

# recorded sequences (tools/strike-gen/sequences.tsv)
@startup()
script seq_cue_1():
    sleep_until(pf_placement_m03_button.used())
    sleep(1.5)
    bundle_c588d132.seq_d_downtown_to_atrium_s01.cue_start()

@startup()
script seq_cue_2():
    sleep_until(bundle_c588d132.seq_d_downtown_to_atrium_s01.is_done())
    bundle_c588d132.seq_d_downtown_obj_s02.cue_start()
# end of recorded sequences
