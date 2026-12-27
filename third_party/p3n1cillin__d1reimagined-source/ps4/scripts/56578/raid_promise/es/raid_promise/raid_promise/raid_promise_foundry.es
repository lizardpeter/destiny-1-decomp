# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_promise\raid_promise\raid_promise_foundry.es
#
# The Foundry: the encounter of foundry_phase, in bundle 2454209309
# (fnv1("raid_promise_foundry")). The community's Vosik at the generators
# (Destinypedia, unverified). Three stations and, around them, four sets of ten
# beacons; grunts in a centre, a right and a left lane, four waves of each; three
# shank squads; the machine boss (sq_machine). Authored from the row names and
# the community description. Ours, not data: the party's walk-in trigger starts
# it (pt_engagement); each of four rounds lights a set of beacons (the four sets
# and four waves per lane suggest four rounds, inferred), raises a station in the
# first three, and brings one wave per lane; the shanks come after the last round.
# Not written: the voltage charges and what they do, the generators' device
# doors, the ho_* hooks, the object monitors, the resurrection prototype and the
# station triggers (README, open items).

@activity_bundle("raid_promise_foundry")
objective obj_machine
static_array<objective, 3> obj_grunts_side
objective obj_shank
squad sq_machine
squad_member sq_machine__boss
static_array<squad, 4> sq_grunts_center
static_array<squad, 4> sq_grunts_right
static_array<squad, 4> sq_grunts_left
squad sq_shank_center
squad sq_shank_right
squad sq_shank_left
static_array<object, 3> station
static_array<object, 10> station_zero_beacon
static_array<object, 10> station_one_beacon
static_array<object, 10> station_two_beacon
static_array<object, 10> station_three_beacon
trigger_volume tv_engagement
player_trigger pt_engagement bind(tv_engagement)
bool boss_dead = false
raid_promise_squadwait cw_0
raid_promise_squadwait cw_1
raid_promise_squadwait cw_2
raid_promise_squadwait cw_3
raid_promise_squadwait cw_4
raid_promise_squadwait cw_5
raid_promise_squadwait cw_6
raid_promise_squadwait cw_7
raid_promise_squadwait cw_8
raid_promise_squadwait cw_9
raid_promise_squadwait cw_10
raid_promise_squadwait cw_11
raid_promise_squadwait cw_12
raid_promise_squadwait cw_13
raid_promise_squadwait cw_14

# The wait on a squad (ours, see raid_promise_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_grunts_center[0]:
        cw_0.mark()
    if sq == sq_grunts_center[1]:
        cw_1.mark()
    if sq == sq_grunts_center[2]:
        cw_2.mark()
    if sq == sq_grunts_center[3]:
        cw_3.mark()
    if sq == sq_grunts_right[0]:
        cw_4.mark()
    if sq == sq_grunts_right[1]:
        cw_5.mark()
    if sq == sq_grunts_right[2]:
        cw_6.mark()
    if sq == sq_grunts_right[3]:
        cw_7.mark()
    if sq == sq_grunts_left[0]:
        cw_8.mark()
    if sq == sq_grunts_left[1]:
        cw_9.mark()
    if sq == sq_grunts_left[2]:
        cw_10.mark()
    if sq == sq_grunts_left[3]:
        cw_11.mark()
    if sq == sq_shank_center:
        cw_12.mark()
    if sq == sq_shank_right:
        cw_13.mark()
    if sq == sq_shank_left:
        cw_14.mark()
    pass

def squad_gone(sq):
    if sq == sq_grunts_center[0]:
        return cw_0.gone(sq_grunts_center[0], "sq_grunts_center[0]", false, "")
    if sq == sq_grunts_center[1]:
        return cw_1.gone(sq_grunts_center[1], "sq_grunts_center[1]", false, "")
    if sq == sq_grunts_center[2]:
        return cw_2.gone(sq_grunts_center[2], "sq_grunts_center[2]", false, "")
    if sq == sq_grunts_center[3]:
        return cw_3.gone(sq_grunts_center[3], "sq_grunts_center[3]", false, "")
    if sq == sq_grunts_right[0]:
        return cw_4.gone(sq_grunts_right[0], "sq_grunts_right[0]", false, "")
    if sq == sq_grunts_right[1]:
        return cw_5.gone(sq_grunts_right[1], "sq_grunts_right[1]", false, "")
    if sq == sq_grunts_right[2]:
        return cw_6.gone(sq_grunts_right[2], "sq_grunts_right[2]", false, "")
    if sq == sq_grunts_right[3]:
        return cw_7.gone(sq_grunts_right[3], "sq_grunts_right[3]", false, "")
    if sq == sq_grunts_left[0]:
        return cw_8.gone(sq_grunts_left[0], "sq_grunts_left[0]", false, "")
    if sq == sq_grunts_left[1]:
        return cw_9.gone(sq_grunts_left[1], "sq_grunts_left[1]", false, "")
    if sq == sq_grunts_left[2]:
        return cw_10.gone(sq_grunts_left[2], "sq_grunts_left[2]", false, "")
    if sq == sq_grunts_left[3]:
        return cw_11.gone(sq_grunts_left[3], "sq_grunts_left[3]", false, "")
    if sq == sq_shank_center:
        return cw_12.gone(sq_shank_center, "sq_shank_center", false, "")
    if sq == sq_shank_right:
        return cw_13.gone(sq_shank_right, "sq_shank_right", false, "")
    if sq == sq_shank_left:
        return cw_14.gone(sq_shank_left, "sq_shank_left", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_grunts_center[0], "sq_grunts_center[0]", false, "") or held
        held = cw_1.observe(sq_grunts_center[1], "sq_grunts_center[1]", false, "") or held
        held = cw_2.observe(sq_grunts_center[2], "sq_grunts_center[2]", false, "") or held
        held = cw_3.observe(sq_grunts_center[3], "sq_grunts_center[3]", false, "") or held
        held = cw_4.observe(sq_grunts_right[0], "sq_grunts_right[0]", false, "") or held
        held = cw_5.observe(sq_grunts_right[1], "sq_grunts_right[1]", false, "") or held
        held = cw_6.observe(sq_grunts_right[2], "sq_grunts_right[2]", false, "") or held
        held = cw_7.observe(sq_grunts_right[3], "sq_grunts_right[3]", false, "") or held
        held = cw_8.observe(sq_grunts_left[0], "sq_grunts_left[0]", false, "") or held
        held = cw_9.observe(sq_grunts_left[1], "sq_grunts_left[1]", false, "") or held
        held = cw_10.observe(sq_grunts_left[2], "sq_grunts_left[2]", false, "") or held
        held = cw_11.observe(sq_grunts_left[3], "sq_grunts_left[3]", false, "") or held
        held = cw_12.observe(sq_shank_center, "sq_shank_center", false, "") or held
        held = cw_13.observe(sq_shank_right, "sq_shank_right", false, "") or held
        held = cw_14.observe(sq_shank_left, "sq_shank_left", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("raid_promise: no squad report from the game yet in this world: waits hold")

def begin():
    sc_foundry.wake()

def place_group(squads, objective_row):
    for sq in squads:
        sq.set_objective(objective_row)
        carry_mark(sq)
        sq.place()

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

def light_beacons(round):
    if round == 0:
        for b in station_zero_beacon:
            b.create()
    elif round == 1:
        for b in station_one_beacon:
            b.create()
    elif round == 2:
        for b in station_two_beacon:
            b.create()
    else:
        for b in station_three_beacon:
            b.create()

def shanks():
    return [sq_shank_center, sq_shank_right, sq_shank_left]

script sc_foundry():
    pt_engagement.reset()
    sleep_until(pt_engagement.is_triggered())
    place_group([sq_machine], obj_machine)
    for round in range(0, 4):
        light_beacons(round)
        if round < 3:
            station[round].create()
        place_group([sq_grunts_center[round]], obj_grunts_side[0])
        place_group([sq_grunts_right[round]], obj_grunts_side[1])
        place_group([sq_grunts_left[round]], obj_grunts_side[2])
        sleep_until(group_dead([sq_grunts_center[round], sq_grunts_right[round], sq_grunts_left[round]]))
    place_group(shanks(), obj_shank)
    sleep_until(group_dead(shanks()))
    sleep_until_timeout(sq_machine__boss.is_alive(), 30)  # open value: a boss killed before it is seen standing must not hang the phase
    sleep_until(not sq_machine__boss.is_alive())
    boss_dead = true

def cleared():
    return boss_dead
