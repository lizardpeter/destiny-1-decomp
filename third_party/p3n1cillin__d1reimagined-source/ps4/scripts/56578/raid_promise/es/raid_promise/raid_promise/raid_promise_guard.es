# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_promise\raid_promise\raid_promise_guard.es
#
# The Server Farm's approach: the encounter of guard_phase, in bundle 3307148441
# (fnv1("raid_promise_guard")). Fallen waves in three lanes before the way to
# Aksis opens. Authored from the row names; community (Destinypedia), unverified,
# only for the idea of lane waves. Ours, not data: the party's walk-in trigger
# (pt_intro) wakes the intro squad and a roar; the three lanes then send three
# infantry squads each, one a round, and the dregs of each lane join in the
# second round; the four shank squads come last. Not written: the cannons'
# objectives, the exhaust vents, the servitor plates, the shields and wipe
# hooks and the squad groups (README, open items).

@activity_bundle("raid_promise_guard")
objective obj_infantry
objective obj_shanks
squad sq_intro
squad sq_fallen_spawn_points
static_array<squad, 3> sq_left_infantry
static_array<squad, 3> sq_right_infantry
static_array<squad, 3> sq_mid_infantry
squad sq_left_dregs
squad sq_right_dregs
squad sq_mid_dregs
static_array<squad, 4> sq_shanks
sequence s_roar
trigger_volume tv_intro
player_trigger pt_intro bind(tv_intro)
bool lanes_done = false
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
raid_promise_squadwait cw_15
raid_promise_squadwait cw_16

# The wait on a squad (ours, see raid_promise_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_intro:
        cw_0.mark()
    if sq == sq_left_infantry[1]:
        cw_1.mark()
    if sq == sq_mid_infantry[1]:
        cw_2.mark()
    if sq == sq_right_infantry[1]:
        cw_3.mark()
    if sq == sq_left_dregs:
        cw_4.mark()
    if sq == sq_mid_dregs:
        cw_5.mark()
    if sq == sq_right_dregs:
        cw_6.mark()
    if sq == sq_left_infantry[0]:
        cw_7.mark()
    if sq == sq_left_infantry[2]:
        cw_8.mark()
    if sq == sq_mid_infantry[0]:
        cw_9.mark()
    if sq == sq_mid_infantry[2]:
        cw_10.mark()
    if sq == sq_right_infantry[0]:
        cw_11.mark()
    if sq == sq_right_infantry[2]:
        cw_12.mark()
    if sq == sq_shanks[0]:
        cw_13.mark()
    if sq == sq_shanks[1]:
        cw_14.mark()
    if sq == sq_shanks[2]:
        cw_15.mark()
    if sq == sq_shanks[3]:
        cw_16.mark()
    pass

def squad_gone(sq):
    if sq == sq_intro:
        return cw_0.gone(sq_intro, "sq_intro", false, "")
    if sq == sq_left_infantry[1]:
        return cw_1.gone(sq_left_infantry[1], "sq_left_infantry[1]", false, "")
    if sq == sq_mid_infantry[1]:
        return cw_2.gone(sq_mid_infantry[1], "sq_mid_infantry[1]", false, "")
    if sq == sq_right_infantry[1]:
        return cw_3.gone(sq_right_infantry[1], "sq_right_infantry[1]", false, "")
    if sq == sq_left_dregs:
        return cw_4.gone(sq_left_dregs, "sq_left_dregs", false, "")
    if sq == sq_mid_dregs:
        return cw_5.gone(sq_mid_dregs, "sq_mid_dregs", false, "")
    if sq == sq_right_dregs:
        return cw_6.gone(sq_right_dregs, "sq_right_dregs", false, "")
    if sq == sq_left_infantry[0]:
        return cw_7.gone(sq_left_infantry[0], "sq_left_infantry[0]", false, "")
    if sq == sq_left_infantry[2]:
        return cw_8.gone(sq_left_infantry[2], "sq_left_infantry[2]", false, "")
    if sq == sq_mid_infantry[0]:
        return cw_9.gone(sq_mid_infantry[0], "sq_mid_infantry[0]", false, "")
    if sq == sq_mid_infantry[2]:
        return cw_10.gone(sq_mid_infantry[2], "sq_mid_infantry[2]", false, "")
    if sq == sq_right_infantry[0]:
        return cw_11.gone(sq_right_infantry[0], "sq_right_infantry[0]", false, "")
    if sq == sq_right_infantry[2]:
        return cw_12.gone(sq_right_infantry[2], "sq_right_infantry[2]", false, "")
    if sq == sq_shanks[0]:
        return cw_13.gone(sq_shanks[0], "sq_shanks[0]", false, "")
    if sq == sq_shanks[1]:
        return cw_14.gone(sq_shanks[1], "sq_shanks[1]", false, "")
    if sq == sq_shanks[2]:
        return cw_15.gone(sq_shanks[2], "sq_shanks[2]", false, "")
    if sq == sq_shanks[3]:
        return cw_16.gone(sq_shanks[3], "sq_shanks[3]", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_intro, "sq_intro", false, "") or held
        held = cw_1.observe(sq_left_infantry[1], "sq_left_infantry[1]", false, "") or held
        held = cw_2.observe(sq_mid_infantry[1], "sq_mid_infantry[1]", false, "") or held
        held = cw_3.observe(sq_right_infantry[1], "sq_right_infantry[1]", false, "") or held
        held = cw_4.observe(sq_left_dregs, "sq_left_dregs", false, "") or held
        held = cw_5.observe(sq_mid_dregs, "sq_mid_dregs", false, "") or held
        held = cw_6.observe(sq_right_dregs, "sq_right_dregs", false, "") or held
        held = cw_7.observe(sq_left_infantry[0], "sq_left_infantry[0]", false, "") or held
        held = cw_8.observe(sq_left_infantry[2], "sq_left_infantry[2]", false, "") or held
        held = cw_9.observe(sq_mid_infantry[0], "sq_mid_infantry[0]", false, "") or held
        held = cw_10.observe(sq_mid_infantry[2], "sq_mid_infantry[2]", false, "") or held
        held = cw_11.observe(sq_right_infantry[0], "sq_right_infantry[0]", false, "") or held
        held = cw_12.observe(sq_right_infantry[2], "sq_right_infantry[2]", false, "") or held
        held = cw_13.observe(sq_shanks[0], "sq_shanks[0]", false, "") or held
        held = cw_14.observe(sq_shanks[1], "sq_shanks[1]", false, "") or held
        held = cw_15.observe(sq_shanks[2], "sq_shanks[2]", false, "") or held
        held = cw_16.observe(sq_shanks[3], "sq_shanks[3]", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("raid_promise: no squad report from the game yet in this world: waits hold")

def begin():
    sc_guard.wake()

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

def lane_round(round):
    if round == 1:
        return [sq_left_infantry[1], sq_mid_infantry[1], sq_right_infantry[1], sq_left_dregs, sq_mid_dregs, sq_right_dregs]
    return [sq_left_infantry[round], sq_mid_infantry[round], sq_right_infantry[round]]

def shank_squads():
    return [sq_shanks[0], sq_shanks[1], sq_shanks[2], sq_shanks[3]]

script sc_guard():
    pt_intro.reset()
    sleep_until(pt_intro.is_triggered())
    s_roar.start()
    place_group([sq_fallen_spawn_points, sq_intro], obj_infantry)
    sleep_until(group_dead([sq_fallen_spawn_points, sq_intro]))
    for round in range(0, 3):
        place_group(lane_round(round), obj_infantry)
        sleep_until(group_dead(lane_round(round)))
    place_group(shank_squads(), obj_shanks)
    sleep_until(group_dead(shank_squads()))
    lanes_done = true

def cleared():
    return lanes_done

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_intro.area_entered()
