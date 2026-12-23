# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_hound\mission_hound\bundle_56182075.es
#
# The trenches: the bundle 0x56182075 (slice set 160; no name found for it). Written: its 30
# squads, in two groups by the names: the trench squads (the three trench dreg squads, the
# captain, Vandal, Servitor and shank squads) and the tank squads (the Siva tank and its skiff
# squad, the three skiffs, the reinforcement squads, the melee squads and the reinforcement
# captain). The groups, the order and that each is placed once the one before is dead are ours.
# Not written: the scorch objects, the server light-up objects, the two enemy objectives and the
# three captain triggers (their volumes carry other names).

@activity_bundle(0x56182075)
bool trenches_done = false
bool tank_done = false
squad hound_trench_1_dreg_squad
squad hound_trench_2_dreg_squad
squad hound_trench_3_dreg_squad
squad hound_trenches_dreg_2_capt_1_squad
squad hound_trenches_vandal_2_shank_1_squad
squad hound_trenches_shank_2_capt_1_squad
squad hound_trenches_capt_1_squad_1
squad hound_trenches_capt_1_squad_2
squad hound_trenches_capt_1_squad_3
squad hound_trenches_dreg_3_squad
squad hound_trenches_vandal_1_squad
squad hound_trenches_vandal_1_squad_1
squad hound_trenches_serv_2_squad
squad hound_trenches_dreg_2_squad
squad hound_trenches_vandal_1_dreg_2_squad
squad hound_trenches_dreg_4_squad
squad hound_trenches_vandal_1_shank_2_squad
squad hound_trenches_shank_2_squad
squad hound_trenches_siva_tank_squad
squad hound_trenches_sivatank_skiff_squad
squad hound_trenches_skiff_1_squad
squad hound_trenches_skiff_2_squad
squad hound_trenches_skiff_3_squad
squad hound_trenches_reinforce_left_squad
squad hound_trenches_reinforce_left_squad_2
squad hound_trenches_reinforce_right_squad
squad hound_trenches_reinforce_right_squad_2
squad hound_trenches_melee_left_squad
squad hound_trenches_melee_right_squad
squad hound_trenches_reinforce_captain_squad
mission_hound_squadwait cw_0
mission_hound_squadwait cw_1
mission_hound_squadwait cw_2
mission_hound_squadwait cw_3
mission_hound_squadwait cw_4
mission_hound_squadwait cw_5
mission_hound_squadwait cw_6
mission_hound_squadwait cw_7
mission_hound_squadwait cw_8
mission_hound_squadwait cw_9
mission_hound_squadwait cw_10
mission_hound_squadwait cw_11
mission_hound_squadwait cw_12
mission_hound_squadwait cw_13
mission_hound_squadwait cw_14
mission_hound_squadwait cw_15
mission_hound_squadwait cw_16
mission_hound_squadwait cw_17
mission_hound_squadwait cw_18
mission_hound_squadwait cw_19
mission_hound_squadwait cw_20
mission_hound_squadwait cw_21
mission_hound_squadwait cw_22
mission_hound_squadwait cw_23
mission_hound_squadwait cw_24
mission_hound_squadwait cw_25
mission_hound_squadwait cw_26
mission_hound_squadwait cw_27
mission_hound_squadwait cw_28
mission_hound_squadwait cw_29

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_hound_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == hound_trench_1_dreg_squad:
        cw_0.mark()
    if sq == hound_trench_2_dreg_squad:
        cw_1.mark()
    if sq == hound_trench_3_dreg_squad:
        cw_2.mark()
    if sq == hound_trenches_dreg_2_capt_1_squad:
        cw_3.mark()
    if sq == hound_trenches_vandal_2_shank_1_squad:
        cw_4.mark()
    if sq == hound_trenches_shank_2_capt_1_squad:
        cw_5.mark()
    if sq == hound_trenches_capt_1_squad_1:
        cw_6.mark()
    if sq == hound_trenches_capt_1_squad_2:
        cw_7.mark()
    if sq == hound_trenches_capt_1_squad_3:
        cw_8.mark()
    if sq == hound_trenches_dreg_3_squad:
        cw_9.mark()
    if sq == hound_trenches_vandal_1_squad:
        cw_10.mark()
    if sq == hound_trenches_vandal_1_squad_1:
        cw_11.mark()
    if sq == hound_trenches_serv_2_squad:
        cw_12.mark()
    if sq == hound_trenches_dreg_2_squad:
        cw_13.mark()
    if sq == hound_trenches_vandal_1_dreg_2_squad:
        cw_14.mark()
    if sq == hound_trenches_dreg_4_squad:
        cw_15.mark()
    if sq == hound_trenches_vandal_1_shank_2_squad:
        cw_16.mark()
    if sq == hound_trenches_shank_2_squad:
        cw_17.mark()
    if sq == hound_trenches_siva_tank_squad:
        cw_18.mark()
    if sq == hound_trenches_sivatank_skiff_squad:
        cw_19.mark()
    if sq == hound_trenches_skiff_1_squad:
        cw_20.mark()
    if sq == hound_trenches_skiff_2_squad:
        cw_21.mark()
    if sq == hound_trenches_skiff_3_squad:
        cw_22.mark()
    if sq == hound_trenches_reinforce_left_squad:
        cw_23.mark()
    if sq == hound_trenches_reinforce_left_squad_2:
        cw_24.mark()
    if sq == hound_trenches_reinforce_right_squad:
        cw_25.mark()
    if sq == hound_trenches_reinforce_right_squad_2:
        cw_26.mark()
    if sq == hound_trenches_melee_left_squad:
        cw_27.mark()
    if sq == hound_trenches_melee_right_squad:
        cw_28.mark()
    if sq == hound_trenches_reinforce_captain_squad:
        cw_29.mark()
    pass

def squad_gone(sq):
    if sq == hound_trench_1_dreg_squad:
        return cw_0.gone(hound_trench_1_dreg_squad, "hound_trench_1_dreg_squad", false, "")
    if sq == hound_trench_2_dreg_squad:
        return cw_1.gone(hound_trench_2_dreg_squad, "hound_trench_2_dreg_squad", false, "")
    if sq == hound_trench_3_dreg_squad:
        return cw_2.gone(hound_trench_3_dreg_squad, "hound_trench_3_dreg_squad", false, "")
    if sq == hound_trenches_dreg_2_capt_1_squad:
        return cw_3.gone(hound_trenches_dreg_2_capt_1_squad, "hound_trenches_dreg_2_capt_1_squad", false, "")
    if sq == hound_trenches_vandal_2_shank_1_squad:
        return cw_4.gone(hound_trenches_vandal_2_shank_1_squad, "hound_trenches_vandal_2_shank_1_squad", false, "")
    if sq == hound_trenches_shank_2_capt_1_squad:
        return cw_5.gone(hound_trenches_shank_2_capt_1_squad, "hound_trenches_shank_2_capt_1_squad", false, "")
    if sq == hound_trenches_capt_1_squad_1:
        return cw_6.gone(hound_trenches_capt_1_squad_1, "hound_trenches_capt_1_squad_1", false, "")
    if sq == hound_trenches_capt_1_squad_2:
        return cw_7.gone(hound_trenches_capt_1_squad_2, "hound_trenches_capt_1_squad_2", false, "")
    if sq == hound_trenches_capt_1_squad_3:
        return cw_8.gone(hound_trenches_capt_1_squad_3, "hound_trenches_capt_1_squad_3", false, "")
    if sq == hound_trenches_dreg_3_squad:
        return cw_9.gone(hound_trenches_dreg_3_squad, "hound_trenches_dreg_3_squad", false, "")
    if sq == hound_trenches_vandal_1_squad:
        return cw_10.gone(hound_trenches_vandal_1_squad, "hound_trenches_vandal_1_squad", false, "")
    if sq == hound_trenches_vandal_1_squad_1:
        return cw_11.gone(hound_trenches_vandal_1_squad_1, "hound_trenches_vandal_1_squad_1", false, "")
    if sq == hound_trenches_serv_2_squad:
        return cw_12.gone(hound_trenches_serv_2_squad, "hound_trenches_serv_2_squad", false, "")
    if sq == hound_trenches_dreg_2_squad:
        return cw_13.gone(hound_trenches_dreg_2_squad, "hound_trenches_dreg_2_squad", false, "")
    if sq == hound_trenches_vandal_1_dreg_2_squad:
        return cw_14.gone(hound_trenches_vandal_1_dreg_2_squad, "hound_trenches_vandal_1_dreg_2_squad", false, "")
    if sq == hound_trenches_dreg_4_squad:
        return cw_15.gone(hound_trenches_dreg_4_squad, "hound_trenches_dreg_4_squad", false, "")
    if sq == hound_trenches_vandal_1_shank_2_squad:
        return cw_16.gone(hound_trenches_vandal_1_shank_2_squad, "hound_trenches_vandal_1_shank_2_squad", false, "")
    if sq == hound_trenches_shank_2_squad:
        return cw_17.gone(hound_trenches_shank_2_squad, "hound_trenches_shank_2_squad", false, "")
    if sq == hound_trenches_siva_tank_squad:
        return cw_18.gone(hound_trenches_siva_tank_squad, "hound_trenches_siva_tank_squad", false, "")
    if sq == hound_trenches_sivatank_skiff_squad:
        return cw_19.gone(hound_trenches_sivatank_skiff_squad, "hound_trenches_sivatank_skiff_squad", false, "")
    if sq == hound_trenches_skiff_1_squad:
        return cw_20.skip("hound_trenches_skiff_1_squad")
    if sq == hound_trenches_skiff_2_squad:
        return cw_21.skip("hound_trenches_skiff_2_squad")
    if sq == hound_trenches_skiff_3_squad:
        return cw_22.skip("hound_trenches_skiff_3_squad")
    if sq == hound_trenches_reinforce_left_squad:
        return cw_23.gone(hound_trenches_reinforce_left_squad, "hound_trenches_reinforce_left_squad", false, "")
    if sq == hound_trenches_reinforce_left_squad_2:
        return cw_24.gone(hound_trenches_reinforce_left_squad_2, "hound_trenches_reinforce_left_squad_2", false, "")
    if sq == hound_trenches_reinforce_right_squad:
        return cw_25.gone(hound_trenches_reinforce_right_squad, "hound_trenches_reinforce_right_squad", false, "")
    if sq == hound_trenches_reinforce_right_squad_2:
        return cw_26.gone(hound_trenches_reinforce_right_squad_2, "hound_trenches_reinforce_right_squad_2", false, "")
    if sq == hound_trenches_melee_left_squad:
        return cw_27.gone(hound_trenches_melee_left_squad, "hound_trenches_melee_left_squad", false, "")
    if sq == hound_trenches_melee_right_squad:
        return cw_28.gone(hound_trenches_melee_right_squad, "hound_trenches_melee_right_squad", true, "in the last fight of this world, before its end")
    if sq == hound_trenches_reinforce_captain_squad:
        return cw_29.gone(hound_trenches_reinforce_captain_squad, "hound_trenches_reinforce_captain_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(hound_trench_1_dreg_squad, "hound_trench_1_dreg_squad", false, "") or held
        held = cw_1.observe(hound_trench_2_dreg_squad, "hound_trench_2_dreg_squad", false, "") or held
        held = cw_2.observe(hound_trench_3_dreg_squad, "hound_trench_3_dreg_squad", false, "") or held
        held = cw_3.observe(hound_trenches_dreg_2_capt_1_squad, "hound_trenches_dreg_2_capt_1_squad", false, "") or held
        held = cw_4.observe(hound_trenches_vandal_2_shank_1_squad, "hound_trenches_vandal_2_shank_1_squad", false, "") or held
        held = cw_5.observe(hound_trenches_shank_2_capt_1_squad, "hound_trenches_shank_2_capt_1_squad", false, "") or held
        held = cw_6.observe(hound_trenches_capt_1_squad_1, "hound_trenches_capt_1_squad_1", false, "") or held
        held = cw_7.observe(hound_trenches_capt_1_squad_2, "hound_trenches_capt_1_squad_2", false, "") or held
        held = cw_8.observe(hound_trenches_capt_1_squad_3, "hound_trenches_capt_1_squad_3", false, "") or held
        held = cw_9.observe(hound_trenches_dreg_3_squad, "hound_trenches_dreg_3_squad", false, "") or held
        held = cw_10.observe(hound_trenches_vandal_1_squad, "hound_trenches_vandal_1_squad", false, "") or held
        held = cw_11.observe(hound_trenches_vandal_1_squad_1, "hound_trenches_vandal_1_squad_1", false, "") or held
        held = cw_12.observe(hound_trenches_serv_2_squad, "hound_trenches_serv_2_squad", false, "") or held
        held = cw_13.observe(hound_trenches_dreg_2_squad, "hound_trenches_dreg_2_squad", false, "") or held
        held = cw_14.observe(hound_trenches_vandal_1_dreg_2_squad, "hound_trenches_vandal_1_dreg_2_squad", false, "") or held
        held = cw_15.observe(hound_trenches_dreg_4_squad, "hound_trenches_dreg_4_squad", false, "") or held
        held = cw_16.observe(hound_trenches_vandal_1_shank_2_squad, "hound_trenches_vandal_1_shank_2_squad", false, "") or held
        held = cw_17.observe(hound_trenches_shank_2_squad, "hound_trenches_shank_2_squad", false, "") or held
        held = cw_18.observe(hound_trenches_siva_tank_squad, "hound_trenches_siva_tank_squad", false, "") or held
        held = cw_19.observe(hound_trenches_sivatank_skiff_squad, "hound_trenches_sivatank_skiff_squad", false, "") or held
        held = cw_23.observe(hound_trenches_reinforce_left_squad, "hound_trenches_reinforce_left_squad", false, "") or held
        held = cw_24.observe(hound_trenches_reinforce_left_squad_2, "hound_trenches_reinforce_left_squad_2", false, "") or held
        held = cw_25.observe(hound_trenches_reinforce_right_squad, "hound_trenches_reinforce_right_squad", false, "") or held
        held = cw_26.observe(hound_trenches_reinforce_right_squad_2, "hound_trenches_reinforce_right_squad_2", false, "") or held
        held = cw_27.observe(hound_trenches_melee_left_squad, "hound_trenches_melee_left_squad", false, "") or held
        held = cw_28.observe(hound_trenches_melee_right_squad, "hound_trenches_melee_right_squad", true, "in the last fight of this world, before its end") or held
        held = cw_29.observe(hound_trenches_reinforce_captain_squad, "hound_trenches_reinforce_captain_squad", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_hound: no squad report from the game yet in this world: waits hold")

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

def begin_trenches():
    sc_trenches.wake()

script sc_trenches():
    place_squads([hound_trench_1_dreg_squad], [])
    sleep_until(squads_dead([hound_trench_1_dreg_squad], []))
    place_squads([hound_trench_2_dreg_squad], [])
    sleep_until(squads_dead([hound_trench_2_dreg_squad], []))
    place_squads([hound_trench_3_dreg_squad], [])
    sleep_until(squads_dead([hound_trench_3_dreg_squad], []))
    place_squads([hound_trenches_dreg_2_capt_1_squad], [])
    sleep_until(squads_dead([hound_trenches_dreg_2_capt_1_squad], []))
    place_squads([hound_trenches_vandal_2_shank_1_squad], [])
    sleep_until(squads_dead([hound_trenches_vandal_2_shank_1_squad], []))
    place_squads([hound_trenches_shank_2_capt_1_squad], [])
    sleep_until(squads_dead([hound_trenches_shank_2_capt_1_squad], []))
    place_squads([hound_trenches_capt_1_squad_1], [])
    sleep_until(squads_dead([hound_trenches_capt_1_squad_1], []))
    place_squads([hound_trenches_capt_1_squad_2], [])
    sleep_until(squads_dead([hound_trenches_capt_1_squad_2], []))
    place_squads([hound_trenches_capt_1_squad_3], [])
    sleep_until(squads_dead([hound_trenches_capt_1_squad_3], []))
    place_squads([hound_trenches_dreg_3_squad], [])
    sleep_until(squads_dead([hound_trenches_dreg_3_squad], []))
    place_squads([hound_trenches_vandal_1_squad], [])
    sleep_until(squads_dead([hound_trenches_vandal_1_squad], []))
    place_squads([hound_trenches_vandal_1_squad_1], [])
    sleep_until(squads_dead([hound_trenches_vandal_1_squad_1], []))
    place_squads([hound_trenches_serv_2_squad], [])
    sleep_until(squads_dead([hound_trenches_serv_2_squad], []))
    place_squads([hound_trenches_dreg_2_squad], [])
    sleep_until(squads_dead([hound_trenches_dreg_2_squad], []))
    place_squads([hound_trenches_vandal_1_dreg_2_squad], [])
    sleep_until(squads_dead([hound_trenches_vandal_1_dreg_2_squad], []))
    place_squads([hound_trenches_dreg_4_squad], [])
    sleep_until(squads_dead([hound_trenches_dreg_4_squad], []))
    place_squads([hound_trenches_vandal_1_shank_2_squad], [])
    sleep_until(squads_dead([hound_trenches_vandal_1_shank_2_squad], []))
    place_squads([hound_trenches_shank_2_squad], [])
    sleep_until(squads_dead([hound_trenches_shank_2_squad], []))
    trenches_done = true

def trenches_cleared():
    return trenches_done

def begin_tank():
    sc_tank.wake()

script sc_tank():
    place_squads([hound_trenches_siva_tank_squad], [])
    sleep_until(squads_dead([hound_trenches_siva_tank_squad], []))
    place_squads([hound_trenches_sivatank_skiff_squad], [])
    sleep_until(squads_dead([hound_trenches_sivatank_skiff_squad], []))
    place_squads([hound_trenches_skiff_1_squad], [])
    sleep_until(squads_dead([hound_trenches_skiff_1_squad], []))
    place_squads([hound_trenches_skiff_2_squad], [])
    sleep_until(squads_dead([hound_trenches_skiff_2_squad], []))
    place_squads([hound_trenches_skiff_3_squad], [])
    sleep_until(squads_dead([hound_trenches_skiff_3_squad], []))
    place_squads([hound_trenches_reinforce_left_squad], [])
    sleep_until(squads_dead([hound_trenches_reinforce_left_squad], []))
    place_squads([hound_trenches_reinforce_left_squad_2], [])
    sleep_until(squads_dead([hound_trenches_reinforce_left_squad_2], []))
    place_squads([hound_trenches_reinforce_right_squad], [])
    sleep_until(squads_dead([hound_trenches_reinforce_right_squad], []))
    place_squads([hound_trenches_reinforce_right_squad_2], [])
    sleep_until(squads_dead([hound_trenches_reinforce_right_squad_2], []))
    place_squads([hound_trenches_melee_left_squad], [])
    sleep_until(squads_dead([hound_trenches_melee_left_squad], []))
    place_squads([hound_trenches_melee_right_squad], [])
    sleep_until(squads_dead([hound_trenches_melee_right_squad], []))
    place_squads([hound_trenches_reinforce_captain_squad], [])
    sleep_until(squads_dead([hound_trenches_reinforce_captain_squad], []))
    tank_done = true

def tank_cleared():
    return tank_done
