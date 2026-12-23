# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_apollo\quest_apollo\bundle_c9515940.es
#
# The lobby: the bundle 0xc9515940 (slice set 96; no name found for it). Written: the 15 squads of
# its two encounters (a: four primary, three anchor and the spawn owner squad; b: three primary,
# one anchor and two secondary). The groups are ours (inferred from the names). Not written: the
# polyp (encounter_b_polyp: a squad and two objects), the two encounters' triggers with their
# volumes, the Taken effect object, the two AI objectives, the squad groups and the psion utility
# prefabs.

@activity_bundle(0xc9515940)
bool a_done = false
bool b_done = false
static_array<squad, 4> encounter_a_primary_squads
static_array<squad, 3> encounter_a_anchor_squads
squad encounter_a_spawn_owner_squad
static_array<squad, 3> encounter_b_primary_squads
static_array<squad, 1> encounter_b_anchor_squads
static_array<squad, 2> encounter_b_secondary_squads
quest_apollo_squadwait cw_0
quest_apollo_squadwait cw_1
quest_apollo_squadwait cw_2
quest_apollo_squadwait cw_3
quest_apollo_squadwait cw_4
quest_apollo_squadwait cw_5
quest_apollo_squadwait cw_6
quest_apollo_squadwait cw_7
quest_apollo_squadwait cw_8
quest_apollo_squadwait cw_9
quest_apollo_squadwait cw_10
quest_apollo_squadwait cw_11
quest_apollo_squadwait cw_12

def arm_squad(sq):
    pass

# The wait on a squad (ours, see quest_apollo_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == encounter_a_primary_squads[0]:
        cw_0.mark()
    if sq == encounter_a_primary_squads[1]:
        cw_1.mark()
    if sq == encounter_a_primary_squads[2]:
        cw_2.mark()
    if sq == encounter_a_primary_squads[3]:
        cw_3.mark()
    if sq == encounter_a_anchor_squads[0]:
        cw_4.mark()
    if sq == encounter_a_anchor_squads[1]:
        cw_5.mark()
    if sq == encounter_a_anchor_squads[2]:
        cw_6.mark()
    if sq == encounter_b_primary_squads[0]:
        cw_7.mark()
    if sq == encounter_b_primary_squads[1]:
        cw_8.mark()
    if sq == encounter_b_primary_squads[2]:
        cw_9.mark()
    if sq == encounter_b_anchor_squads[0]:
        cw_10.mark()
    if sq == encounter_b_secondary_squads[0]:
        cw_11.mark()
    if sq == encounter_b_secondary_squads[1]:
        cw_12.mark()
    pass

def squad_gone(sq):
    if sq == encounter_a_primary_squads[0]:
        return cw_0.gone(encounter_a_primary_squads[0], "encounter_a_primary_squads[0]", false, "")
    if sq == encounter_a_primary_squads[1]:
        return cw_1.gone(encounter_a_primary_squads[1], "encounter_a_primary_squads[1]", false, "")
    if sq == encounter_a_primary_squads[2]:
        return cw_2.gone(encounter_a_primary_squads[2], "encounter_a_primary_squads[2]", false, "")
    if sq == encounter_a_primary_squads[3]:
        return cw_3.gone(encounter_a_primary_squads[3], "encounter_a_primary_squads[3]", false, "")
    if sq == encounter_a_anchor_squads[0]:
        return cw_4.gone(encounter_a_anchor_squads[0], "encounter_a_anchor_squads[0]", false, "")
    if sq == encounter_a_anchor_squads[1]:
        return cw_5.gone(encounter_a_anchor_squads[1], "encounter_a_anchor_squads[1]", false, "")
    if sq == encounter_a_anchor_squads[2]:
        return cw_6.gone(encounter_a_anchor_squads[2], "encounter_a_anchor_squads[2]", false, "")
    if sq == encounter_b_primary_squads[0]:
        return cw_7.gone(encounter_b_primary_squads[0], "encounter_b_primary_squads[0]", false, "")
    if sq == encounter_b_primary_squads[1]:
        return cw_8.gone(encounter_b_primary_squads[1], "encounter_b_primary_squads[1]", false, "")
    if sq == encounter_b_primary_squads[2]:
        return cw_9.gone(encounter_b_primary_squads[2], "encounter_b_primary_squads[2]", false, "")
    if sq == encounter_b_anchor_squads[0]:
        return cw_10.gone(encounter_b_anchor_squads[0], "encounter_b_anchor_squads[0]", false, "")
    if sq == encounter_b_secondary_squads[0]:
        return cw_11.gone(encounter_b_secondary_squads[0], "encounter_b_secondary_squads[0]", false, "")
    if sq == encounter_b_secondary_squads[1]:
        return cw_12.gone(encounter_b_secondary_squads[1], "encounter_b_secondary_squads[1]", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(encounter_a_primary_squads[0], "encounter_a_primary_squads[0]", false, "") or held
        held = cw_1.observe(encounter_a_primary_squads[1], "encounter_a_primary_squads[1]", false, "") or held
        held = cw_2.observe(encounter_a_primary_squads[2], "encounter_a_primary_squads[2]", false, "") or held
        held = cw_3.observe(encounter_a_primary_squads[3], "encounter_a_primary_squads[3]", false, "") or held
        held = cw_4.observe(encounter_a_anchor_squads[0], "encounter_a_anchor_squads[0]", false, "") or held
        held = cw_5.observe(encounter_a_anchor_squads[1], "encounter_a_anchor_squads[1]", false, "") or held
        held = cw_6.observe(encounter_a_anchor_squads[2], "encounter_a_anchor_squads[2]", false, "") or held
        held = cw_7.observe(encounter_b_primary_squads[0], "encounter_b_primary_squads[0]", false, "") or held
        held = cw_8.observe(encounter_b_primary_squads[1], "encounter_b_primary_squads[1]", false, "") or held
        held = cw_9.observe(encounter_b_primary_squads[2], "encounter_b_primary_squads[2]", false, "") or held
        held = cw_10.observe(encounter_b_anchor_squads[0], "encounter_b_anchor_squads[0]", false, "") or held
        held = cw_11.observe(encounter_b_secondary_squads[0], "encounter_b_secondary_squads[0]", false, "") or held
        held = cw_12.observe(encounter_b_secondary_squads[1], "encounter_b_secondary_squads[1]", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_apollo: no squad report from the game yet in this world: waits hold")

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        carry_mark(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
            carry_mark(sq)
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

def arrays_dead(groups):
    ok = true
    for group in groups:
        for sq in group:
            if not squad_gone(sq):
                ok = false
    return ok

def squads_dead(squads, groups):
    a = group_dead(squads)
    b = arrays_dead(groups)
    return a and b

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

def begin_a():
    sc_a.wake()

script sc_a():
    place_squads([encounter_a_spawn_owner_squad], [encounter_a_primary_squads, encounter_a_anchor_squads])
    sleep_until(squads_dead([encounter_a_spawn_owner_squad], [encounter_a_primary_squads, encounter_a_anchor_squads]))
    a_done = true

def a_cleared():
    return a_done

def begin_b():
    sc_b.wake()

script sc_b():
    place_squads([], [encounter_b_primary_squads, encounter_b_anchor_squads, encounter_b_secondary_squads])
    sleep_until(squads_dead([], [encounter_b_primary_squads, encounter_b_anchor_squads, encounter_b_secondary_squads]))
    b_done = true

def b_cleared():
    return b_done
