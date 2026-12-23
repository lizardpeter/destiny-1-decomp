# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_apollo\quest_apollo\bundle_fa1c069f.es
#
# The upper garden: the bundle 0xfa1c069f (slice set 200; no name found for it). Written: the
# Shade, the boss, the three turrets, the three waves (primary, assault and sniper squads) and the
# warp gate's squad (an instance of quest_apollo_gate). The groups and their order are ours
# (inferred from the names). Not written: the Shade's teleport trigger, point and volume, the
# three kill volumes, the background blights and their trigger, the Taken effect object, the AI
# objective, the squad groups and the trooper utility prefabs.

@activity_bundle(0xfa1c069f)
bool garden_done = false
squad shade_squad
static_array<squad, 3> turret_squads
static_array<squad, 1> wave_1_primary_squads
static_array<squad, 1> wave_1_assault_squads
static_array<squad, 3> wave_2_primary_squads
static_array<squad, 2> wave_2_assault_squads
static_array<squad, 2> wave_2_sniper_squads
static_array<squad, 1> wave_3_primary_squads
static_array<squad, 2> wave_3_sniper_squads
squad boss_squad
objective ai_objective
quest_apollo_gate warp_gate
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
    sq.set_objective(ai_objective)

# The wait on a squad (ours, see quest_apollo_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == wave_1_primary_squads[0]:
        cw_0.mark()
    if sq == wave_1_assault_squads[0]:
        cw_1.mark()
    if sq == wave_2_primary_squads[0]:
        cw_2.mark()
    if sq == wave_2_primary_squads[1]:
        cw_3.mark()
    if sq == wave_2_primary_squads[2]:
        cw_4.mark()
    if sq == wave_2_assault_squads[0]:
        cw_5.mark()
    if sq == wave_2_assault_squads[1]:
        cw_6.mark()
    if sq == wave_2_sniper_squads[0]:
        cw_7.mark()
    if sq == wave_2_sniper_squads[1]:
        cw_8.mark()
    if sq == wave_3_primary_squads[0]:
        cw_9.mark()
    if sq == wave_3_sniper_squads[0]:
        cw_10.mark()
    if sq == wave_3_sniper_squads[1]:
        cw_11.mark()
    if sq == boss_squad:
        cw_12.mark()
    pass

def squad_gone(sq):
    if sq == wave_1_primary_squads[0]:
        return cw_0.gone(wave_1_primary_squads[0], "wave_1_primary_squads[0]", false, "")
    if sq == wave_1_assault_squads[0]:
        return cw_1.gone(wave_1_assault_squads[0], "wave_1_assault_squads[0]", false, "")
    if sq == wave_2_primary_squads[0]:
        return cw_2.gone(wave_2_primary_squads[0], "wave_2_primary_squads[0]", false, "")
    if sq == wave_2_primary_squads[1]:
        return cw_3.gone(wave_2_primary_squads[1], "wave_2_primary_squads[1]", false, "")
    if sq == wave_2_primary_squads[2]:
        return cw_4.gone(wave_2_primary_squads[2], "wave_2_primary_squads[2]", false, "")
    if sq == wave_2_assault_squads[0]:
        return cw_5.gone(wave_2_assault_squads[0], "wave_2_assault_squads[0]", false, "")
    if sq == wave_2_assault_squads[1]:
        return cw_6.gone(wave_2_assault_squads[1], "wave_2_assault_squads[1]", false, "")
    if sq == wave_2_sniper_squads[0]:
        return cw_7.gone(wave_2_sniper_squads[0], "wave_2_sniper_squads[0]", false, "")
    if sq == wave_2_sniper_squads[1]:
        return cw_8.gone(wave_2_sniper_squads[1], "wave_2_sniper_squads[1]", false, "")
    if sq == wave_3_primary_squads[0]:
        return cw_9.gone(wave_3_primary_squads[0], "wave_3_primary_squads[0]", true, "in the last fight of this world, before its end")
    if sq == wave_3_sniper_squads[0]:
        return cw_10.gone(wave_3_sniper_squads[0], "wave_3_sniper_squads[0]", true, "in the last fight of this world, before its end")
    if sq == wave_3_sniper_squads[1]:
        return cw_11.gone(wave_3_sniper_squads[1], "wave_3_sniper_squads[1]", true, "in the last fight of this world, before its end")
    if sq == boss_squad:
        return cw_12.gone(boss_squad, "boss_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(wave_1_primary_squads[0], "wave_1_primary_squads[0]", false, "") or held
        held = cw_1.observe(wave_1_assault_squads[0], "wave_1_assault_squads[0]", false, "") or held
        held = cw_2.observe(wave_2_primary_squads[0], "wave_2_primary_squads[0]", false, "") or held
        held = cw_3.observe(wave_2_primary_squads[1], "wave_2_primary_squads[1]", false, "") or held
        held = cw_4.observe(wave_2_primary_squads[2], "wave_2_primary_squads[2]", false, "") or held
        held = cw_5.observe(wave_2_assault_squads[0], "wave_2_assault_squads[0]", false, "") or held
        held = cw_6.observe(wave_2_assault_squads[1], "wave_2_assault_squads[1]", false, "") or held
        held = cw_7.observe(wave_2_sniper_squads[0], "wave_2_sniper_squads[0]", false, "") or held
        held = cw_8.observe(wave_2_sniper_squads[1], "wave_2_sniper_squads[1]", false, "") or held
        held = cw_9.observe(wave_3_primary_squads[0], "wave_3_primary_squads[0]", true, "in the last fight of this world, before its end") or held
        held = cw_10.observe(wave_3_sniper_squads[0], "wave_3_sniper_squads[0]", true, "in the last fight of this world, before its end") or held
        held = cw_11.observe(wave_3_sniper_squads[1], "wave_3_sniper_squads[1]", true, "in the last fight of this world, before its end") or held
        held = cw_12.observe(boss_squad, "boss_squad", true, "in the last fight of this world, before its end") or held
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

def place_gate():
    warp_gate.place_all()

def begin_garden():
    sc_garden.wake()

script sc_garden():
    place_squads([shade_squad], [turret_squads])
    place_squads([], [wave_1_primary_squads, wave_1_assault_squads])
    sleep_until(squads_dead([], [wave_1_primary_squads, wave_1_assault_squads]))
    place_squads([], [wave_2_primary_squads, wave_2_assault_squads, wave_2_sniper_squads])
    sleep_until(squads_dead([], [wave_2_primary_squads, wave_2_assault_squads, wave_2_sniper_squads]))
    place_squads([], [wave_3_primary_squads, wave_3_sniper_squads])
    sleep_until(squads_dead([], [wave_3_primary_squads, wave_3_sniper_squads]))
    place_squads([boss_squad], [])
    sleep_until(squads_dead([boss_squad], []))
    garden_done = true

def garden_cleared():
    return garden_done
