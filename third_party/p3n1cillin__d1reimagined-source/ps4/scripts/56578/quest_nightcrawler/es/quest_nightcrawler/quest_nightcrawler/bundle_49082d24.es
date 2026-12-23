# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_nightcrawler\quest_nightcrawler\bundle_49082d24.es
#
# The deck and the captain's chamber: the bundle 0x49082d24 (slice set 40; no name found for it).
# Written: the squads (the captain's, the two dreg squads, the deck squads left, right, high left,
# high right, high mid and mid, the three captain squads, the chamber squad, the ultra and its add
# and the skiff), the two dropship prefabs (sp_drop_a and sp_drop_b: each one squad and its
# dropship) and the skiff's monitor with its volume (the skiff waits on it, inferred from the
# names). The order, and that the deck comes before the captain's chamber, are ours. Not written:
# the main objective, the prefabs' objectives, monitors, volumes and paths, the skiff's control
# point, the squad groups, the firing areas and influencer sets: nothing says what places them.

@activity_bundle(0x49082d24)
bool deck_done = false
bool captain_done = false
static_array<squad, 2> dreg_squads
squad sq_left
squad sq_right
objective main_objective
squad sq_hi_left
squad sq_hi_right
squad sq_hi_mid
squad sq_mid
squad sq_skiff_a
squad sq_chamber_int_a
squad sq_cap_a
squad sq_cap_b
squad sq_cap_c
squad sq_ultra
squad sq_ultra_add
squad captain_squad
quest_nightcrawler_prefab1_ship sp_drop_a
quest_nightcrawler_prefab1_ship sp_drop_b
trigger_volume tv_skiff
player_monitor pm_skiff bind(tv_skiff)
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
quest_nightcrawler_squadwait cw_10
quest_nightcrawler_squadwait cw_11
quest_nightcrawler_squadwait cw_12
quest_nightcrawler_squadwait cw_13
quest_nightcrawler_squadwait cw_14
quest_nightcrawler_squadwait cw_15

def arm_squad(sq):
    sq.set_objective(main_objective)

# The wait on a squad (ours, see quest_nightcrawler_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_left:
        cw_0.mark()
    if sq == sq_right:
        cw_1.mark()
    if sq == dreg_squads[0]:
        cw_2.mark()
    if sq == dreg_squads[1]:
        cw_3.mark()
    if sq == sq_hi_left:
        cw_4.mark()
    if sq == sq_hi_right:
        cw_5.mark()
    if sq == sq_hi_mid:
        cw_6.mark()
    if sq == sq_mid:
        cw_7.mark()
    if sq == sq_skiff_a:
        cw_8.mark()
    if sq == sq_chamber_int_a:
        cw_9.mark()
    if sq == sq_cap_a:
        cw_10.mark()
    if sq == sq_cap_b:
        cw_11.mark()
    if sq == sq_cap_c:
        cw_12.mark()
    if sq == sq_ultra:
        cw_13.mark()
    if sq == sq_ultra_add:
        cw_14.mark()
    if sq == captain_squad:
        cw_15.mark()
    pass

def squad_gone(sq):
    if sq == sq_left:
        return cw_0.gone(sq_left, "sq_left", false, "")
    if sq == sq_right:
        return cw_1.gone(sq_right, "sq_right", false, "")
    if sq == dreg_squads[0]:
        return cw_2.gone(dreg_squads[0], "dreg_squads[0]", false, "")
    if sq == dreg_squads[1]:
        return cw_3.gone(dreg_squads[1], "dreg_squads[1]", false, "")
    if sq == sq_hi_left:
        return cw_4.gone(sq_hi_left, "sq_hi_left", false, "")
    if sq == sq_hi_right:
        return cw_5.gone(sq_hi_right, "sq_hi_right", false, "")
    if sq == sq_hi_mid:
        return cw_6.gone(sq_hi_mid, "sq_hi_mid", false, "")
    if sq == sq_mid:
        return cw_7.gone(sq_mid, "sq_mid", false, "")
    if sq == sq_skiff_a:
        return cw_8.skip("sq_skiff_a")
    if sq == sq_chamber_int_a:
        return cw_9.gone(sq_chamber_int_a, "sq_chamber_int_a", false, "")
    if sq == sq_cap_a:
        return cw_10.gone(sq_cap_a, "sq_cap_a", false, "")
    if sq == sq_cap_b:
        return cw_11.gone(sq_cap_b, "sq_cap_b", false, "")
    if sq == sq_cap_c:
        return cw_12.gone(sq_cap_c, "sq_cap_c", false, "")
    if sq == sq_ultra:
        return cw_13.gone(sq_ultra, "sq_ultra", true, "in the last fight of this world, before its end")
    if sq == sq_ultra_add:
        return cw_14.gone(sq_ultra_add, "sq_ultra_add", true, "in the last fight of this world, before its end")
    if sq == captain_squad:
        return cw_15.gone(captain_squad, "captain_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_left, "sq_left", false, "") or held
        held = cw_1.observe(sq_right, "sq_right", false, "") or held
        held = cw_2.observe(dreg_squads[0], "dreg_squads[0]", false, "") or held
        held = cw_3.observe(dreg_squads[1], "dreg_squads[1]", false, "") or held
        held = cw_4.observe(sq_hi_left, "sq_hi_left", false, "") or held
        held = cw_5.observe(sq_hi_right, "sq_hi_right", false, "") or held
        held = cw_6.observe(sq_hi_mid, "sq_hi_mid", false, "") or held
        held = cw_7.observe(sq_mid, "sq_mid", false, "") or held
        held = cw_9.observe(sq_chamber_int_a, "sq_chamber_int_a", false, "") or held
        held = cw_10.observe(sq_cap_a, "sq_cap_a", false, "") or held
        held = cw_11.observe(sq_cap_b, "sq_cap_b", false, "") or held
        held = cw_12.observe(sq_cap_c, "sq_cap_c", false, "") or held
        held = cw_13.observe(sq_ultra, "sq_ultra", true, "in the last fight of this world, before its end") or held
        held = cw_14.observe(sq_ultra_add, "sq_ultra_add", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(captain_squad, "captain_squad", true, "in the last fight of this world, before its end") or held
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

def begin_deck():
    sc_deck.wake()

script sc_deck():
    place_squads([sq_left, sq_right], [dreg_squads])
    sleep_until(squads_dead([sq_left, sq_right], [dreg_squads]))
    place_squads([sq_hi_left, sq_hi_right, sq_hi_mid], [])
    sleep_until(squads_dead([sq_hi_left, sq_hi_right, sq_hi_mid], []))
    place_squads([sq_mid], [])
    sleep_until(squads_dead([sq_mid], []))
    sp_drop_a.place_all()
    sleep_until(sp_drop_a.dead())
    sp_drop_b.place_all()
    sleep_until(sp_drop_b.dead())
    sleep_until(pm_skiff.test_any_inside())
    place_squads([sq_skiff_a], [])
    sleep_until(squads_dead([sq_skiff_a], []))
    deck_done = true

def deck_cleared():
    return deck_done

def begin_captain():
    sc_captain.wake()

script sc_captain():
    place_squads([sq_chamber_int_a], [])
    sleep_until(squads_dead([sq_chamber_int_a], []))
    place_squads([sq_cap_a, sq_cap_b, sq_cap_c], [])
    sleep_until(squads_dead([sq_cap_a, sq_cap_b, sq_cap_c], []))
    place_squads([sq_ultra, sq_ultra_add], [])
    sleep_until(squads_dead([sq_ultra, sq_ultra_add], []))
    place_squads([captain_squad], [])
    sleep_until(squads_dead([captain_squad], []))
    captain_done = true

def captain_cleared():
    return captain_done
