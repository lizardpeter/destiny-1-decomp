# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_nightcrawler\quest_nightcrawler\bundle_94725a35.es
#
# The wormway: the bundle 0x94725a35 (slice set 112; no name found for it). Written: the ten
# squads (the left, right and mid squads and the two wizards) and the two dropship prefabs
# (sp_drop_a and sp_drop_b: each one squad and its dropship). The order is ours (inferred from the
# names: the left and right squads first, the mid squads and the wizards next, the dropships
# last). Not written: the door object, the prefabs' objectives, monitors, volumes and paths, the
# enemy objective, the squad groups, the firing areas and influencer sets: nothing says what
# places them.

@activity_bundle(0x94725a35)
bool front_done = false
bool rest_done = false
squad sq_left_1_a
squad sq_right_1_a
objective main_objective
squad sq_left_1_b
squad sq_right_1_b
squad sq_mid_l_1_a
squad sq_mid_r_1_a
squad sq_mid_l_2_a
squad sq_mid_r_2_a
squad sq_wiz_l
squad sq_wiz_r
quest_nightcrawler_prefab1_ship sp_drop_a
quest_nightcrawler_prefab1_ship sp_drop_b
quest_nightcrawler_squadwait cw_0
quest_nightcrawler_squadwait cw_1
quest_nightcrawler_squadwait cw_2
quest_nightcrawler_squadwait cw_3
quest_nightcrawler_squadwait cw_4
quest_nightcrawler_squadwait cw_5
quest_nightcrawler_squadwait cw_6
quest_nightcrawler_squadwait cw_7
quest_nightcrawler_squadwait cw_8
quest_nightcrawler_squadwait cw_9

def arm_squad(sq):
    sq.set_objective(main_objective)

# The wait on a squad (ours, see quest_nightcrawler_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_left_1_a:
        cw_0.mark()
    if sq == sq_right_1_a:
        cw_1.mark()
    if sq == sq_left_1_b:
        cw_2.mark()
    if sq == sq_right_1_b:
        cw_3.mark()
    if sq == sq_mid_l_1_a:
        cw_4.mark()
    if sq == sq_mid_r_1_a:
        cw_5.mark()
    if sq == sq_mid_l_2_a:
        cw_6.mark()
    if sq == sq_mid_r_2_a:
        cw_7.mark()
    if sq == sq_wiz_l:
        cw_8.mark()
    if sq == sq_wiz_r:
        cw_9.mark()
    pass

def squad_gone(sq):
    if sq == sq_left_1_a:
        return cw_0.gone(sq_left_1_a, "sq_left_1_a", false, "")
    if sq == sq_right_1_a:
        return cw_1.gone(sq_right_1_a, "sq_right_1_a", false, "")
    if sq == sq_left_1_b:
        return cw_2.gone(sq_left_1_b, "sq_left_1_b", false, "")
    if sq == sq_right_1_b:
        return cw_3.gone(sq_right_1_b, "sq_right_1_b", false, "")
    if sq == sq_mid_l_1_a:
        return cw_4.gone(sq_mid_l_1_a, "sq_mid_l_1_a", false, "")
    if sq == sq_mid_r_1_a:
        return cw_5.gone(sq_mid_r_1_a, "sq_mid_r_1_a", false, "")
    if sq == sq_mid_l_2_a:
        return cw_6.gone(sq_mid_l_2_a, "sq_mid_l_2_a", false, "")
    if sq == sq_mid_r_2_a:
        return cw_7.gone(sq_mid_r_2_a, "sq_mid_r_2_a", false, "")
    if sq == sq_wiz_l:
        return cw_8.gone(sq_wiz_l, "sq_wiz_l", false, "")
    if sq == sq_wiz_r:
        return cw_9.gone(sq_wiz_r, "sq_wiz_r", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_left_1_a, "sq_left_1_a", false, "") or held
        held = cw_1.observe(sq_right_1_a, "sq_right_1_a", false, "") or held
        held = cw_2.observe(sq_left_1_b, "sq_left_1_b", false, "") or held
        held = cw_3.observe(sq_right_1_b, "sq_right_1_b", false, "") or held
        held = cw_4.observe(sq_mid_l_1_a, "sq_mid_l_1_a", false, "") or held
        held = cw_5.observe(sq_mid_r_1_a, "sq_mid_r_1_a", false, "") or held
        held = cw_6.observe(sq_mid_l_2_a, "sq_mid_l_2_a", false, "") or held
        held = cw_7.observe(sq_mid_r_2_a, "sq_mid_r_2_a", false, "") or held
        held = cw_8.observe(sq_wiz_l, "sq_wiz_l", false, "") or held
        held = cw_9.observe(sq_wiz_r, "sq_wiz_r", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_nightcrawler: no squad report from the game yet in this world: waits hold")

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

def begin_front():
    sc_front.wake()

script sc_front():
    place_squads([sq_left_1_a, sq_right_1_a], [])
    sleep_until(squads_dead([sq_left_1_a, sq_right_1_a], []))
    place_squads([sq_left_1_b, sq_right_1_b], [])
    sleep_until(squads_dead([sq_left_1_b, sq_right_1_b], []))
    front_done = true

def front_cleared():
    return front_done

def begin_rest():
    sc_rest.wake()

script sc_rest():
    place_squads([sq_mid_l_1_a, sq_mid_r_1_a], [])
    sleep_until(squads_dead([sq_mid_l_1_a, sq_mid_r_1_a], []))
    place_squads([sq_mid_l_2_a, sq_mid_r_2_a], [])
    sleep_until(squads_dead([sq_mid_l_2_a, sq_mid_r_2_a], []))
    place_squads([sq_wiz_l, sq_wiz_r], [])
    sleep_until(squads_dead([sq_wiz_l, sq_wiz_r], []))
    sp_drop_a.place_all()
    sleep_until(sp_drop_a.dead())
    sp_drop_b.place_all()
    sleep_until(sp_drop_b.dead())
    rest_done = true

def rest_cleared():
    return rest_done
