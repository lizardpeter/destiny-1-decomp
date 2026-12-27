# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m4_uppercitadel\act_moon_m4_uppercitadel\enc_hellmouth_amb1.es
#
# The Hellmouth's ambient bundle (slice set 16): written here are only the henge's two waves,
# pf_encounter_simple_henge_wave1_a and _b (classes act_moon_m4_uppercitadel_henge_a and
# act_moon_m4_uppercitadel_henge_b), which the henge kill waits on. The rest of the bundle (the
# patrols, the village, the dropship, the events) is not written. Authored from the rows and the
# tasks of the waves' objectives; that the first wave comes first and the second when the first
# has fallen is ours.

@activity_bundle("enc_hellmouth_amb1")
bool henge_done = false
act_moon_m4_uppercitadel_henge_a pf_encounter_simple_henge_wave1_a
act_moon_m4_uppercitadel_henge_b pf_encounter_simple_henge_wave1_b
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

def begin_henge():
    sc_henge.wake()

script sc_henge():
    pf_encounter_simple_henge_wave1_a.place_all()
    sleep_until(pf_encounter_simple_henge_wave1_a.fallen())
    pf_encounter_simple_henge_wave1_b.place_all()
    sleep_until(pf_encounter_simple_henge_wave1_b.fallen())
    henge_done = true

def henge_cleared():
    return henge_done

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = pf_encounter_simple_henge_wave1_a.observe()
        held = pf_encounter_simple_henge_wave1_b.observe() or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_moon_m4_uppercitadel: no squad report from the game yet in this world: waits hold")

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return pf_encounter_simple_henge_wave1_a._squad[0].area_entered()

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
