# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m05_vault\act_venus_m05_vault\enc_vault_m05.es
#
# The vault: the encounter of phase_vault_objective02, in the bundle enc_vault_m05 (slice set
# 208). Five waves of Fallen (wave0 to wave4, with a servitor major), two interior groups (int1,
# int2, with two vandals) and six follow squads, with the two ambush volumes and the follow-up
# monitor and volume. Authored from the row names; the order is ours (the rows say neither). Not
# written: the dynamic and explosive candy objects, the 60 firing areas and their influencers, the
# squad groups (the rows list no children), the follow tasks (obj_vault_m05__task_follow and its
# stealth variant) and the kill volume.

@activity_bundle("enc_vault_m05")
bool defend_done = false
bool kill_done = false
trigger_volume tv_ambush1
player_trigger pt_ambush1 bind(tv_ambush1)
trigger_volume tv_ambush2
player_trigger pt_ambush2 bind(tv_ambush2)
player_monitor pm_follow_up
squad sq_wave0_f1
squad sq_wave0_f2
objective obj_vault_m05
squad sq_wave1_f1
squad sq_wave1_f2
squad sq_wave1_f3
squad sq_wave1_f4
squad sq_wave2_f1
squad sq_wave2_f2
squad sq_wave2_f3
squad sq_wave2_f4
squad sq_wave3_f1
squad sq_wave3_f2
squad sq_wave3_f3
squad sq_wave3_f4
squad sq_wave3_f5
squad sq_wave4_f1
squad sq_wave4_f2
squad sq_wave4_f3
squad sq_wave4_f4
squad sq_wave4_f5
squad sq_wave4_f6
squad sq_int1_f1
squad sq_int1_f2
squad sq_int1_f3
squad sq_int1_f4
squad sq_int1_f5
squad sq_int2_f1
squad sq_int2_f2
squad sq_int2_f3
squad sq_int2_f4
squad sq_int2_f5
squad sq_int2_f6
squad sq_follow_f1
squad sq_follow_f2
squad sq_follow_f3
squad sq_follow_f4
squad sq_follow_f5
squad sq_follow_f6
act_venus_m05_vault_squadwait cw_0
act_venus_m05_vault_squadwait cw_1
act_venus_m05_vault_squadwait cw_2
act_venus_m05_vault_squadwait cw_3
act_venus_m05_vault_squadwait cw_4
act_venus_m05_vault_squadwait cw_5
act_venus_m05_vault_squadwait cw_6
act_venus_m05_vault_squadwait cw_7
act_venus_m05_vault_squadwait cw_8
act_venus_m05_vault_squadwait cw_9
act_venus_m05_vault_squadwait cw_10
act_venus_m05_vault_squadwait cw_11
act_venus_m05_vault_squadwait cw_12
act_venus_m05_vault_squadwait cw_13
act_venus_m05_vault_squadwait cw_14
act_venus_m05_vault_squadwait cw_15
act_venus_m05_vault_squadwait cw_16
act_venus_m05_vault_squadwait cw_17
act_venus_m05_vault_squadwait cw_18
act_venus_m05_vault_squadwait cw_19
act_venus_m05_vault_squadwait cw_20
act_venus_m05_vault_squadwait cw_21
act_venus_m05_vault_squadwait cw_22
act_venus_m05_vault_squadwait cw_23
act_venus_m05_vault_squadwait cw_24
act_venus_m05_vault_squadwait cw_25
act_venus_m05_vault_squadwait cw_26
act_venus_m05_vault_squadwait cw_27
act_venus_m05_vault_squadwait cw_28
act_venus_m05_vault_squadwait cw_29
act_venus_m05_vault_squadwait cw_30
act_venus_m05_vault_squadwait cw_31
act_venus_m05_vault_squadwait cw_32
act_venus_m05_vault_squadwait cw_33
act_venus_m05_vault_squadwait cw_34
act_venus_m05_vault_squadwait cw_35
act_venus_m05_vault_squadwait cw_36
act_venus_m05_vault_squadwait cw_37

def arm_squad(sq):
    sq.set_objective(obj_vault_m05)

# The wait on a squad (ours, see act_venus_m05_vault_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_wave0_f1:
        cw_0.mark()
    if sq == sq_wave0_f2:
        cw_1.mark()
    if sq == sq_wave1_f1:
        cw_2.mark()
    if sq == sq_wave1_f2:
        cw_3.mark()
    if sq == sq_wave1_f3:
        cw_4.mark()
    if sq == sq_wave1_f4:
        cw_5.mark()
    if sq == sq_wave2_f1:
        cw_6.mark()
    if sq == sq_wave2_f2:
        cw_7.mark()
    if sq == sq_wave2_f3:
        cw_8.mark()
    if sq == sq_wave2_f4:
        cw_9.mark()
    if sq == sq_wave3_f1:
        cw_10.mark()
    if sq == sq_wave3_f2:
        cw_11.mark()
    if sq == sq_wave3_f3:
        cw_12.mark()
    if sq == sq_wave3_f4:
        cw_13.mark()
    if sq == sq_wave3_f5:
        cw_14.mark()
    if sq == sq_wave4_f1:
        cw_15.mark()
    if sq == sq_wave4_f2:
        cw_16.mark()
    if sq == sq_wave4_f3:
        cw_17.mark()
    if sq == sq_wave4_f4:
        cw_18.mark()
    if sq == sq_wave4_f5:
        cw_19.mark()
    if sq == sq_wave4_f6:
        cw_20.mark()
    if sq == sq_int1_f1:
        cw_21.mark()
    if sq == sq_int1_f2:
        cw_22.mark()
    if sq == sq_int1_f3:
        cw_23.mark()
    if sq == sq_int1_f4:
        cw_24.mark()
    if sq == sq_int1_f5:
        cw_25.mark()
    if sq == sq_int2_f1:
        cw_26.mark()
    if sq == sq_int2_f2:
        cw_27.mark()
    if sq == sq_int2_f3:
        cw_28.mark()
    if sq == sq_int2_f4:
        cw_29.mark()
    if sq == sq_int2_f5:
        cw_30.mark()
    if sq == sq_int2_f6:
        cw_31.mark()
    if sq == sq_follow_f1:
        cw_32.mark()
    if sq == sq_follow_f2:
        cw_33.mark()
    if sq == sq_follow_f3:
        cw_34.mark()
    if sq == sq_follow_f4:
        cw_35.mark()
    if sq == sq_follow_f5:
        cw_36.mark()
    if sq == sq_follow_f6:
        cw_37.mark()
    pass

def squad_gone(sq):
    if sq == sq_wave0_f1:
        return cw_0.gone(sq_wave0_f1, "sq_wave0_f1", false, "")
    if sq == sq_wave0_f2:
        return cw_1.gone(sq_wave0_f2, "sq_wave0_f2", false, "")
    if sq == sq_wave1_f1:
        return cw_2.gone(sq_wave1_f1, "sq_wave1_f1", false, "")
    if sq == sq_wave1_f2:
        return cw_3.gone(sq_wave1_f2, "sq_wave1_f2", false, "")
    if sq == sq_wave1_f3:
        return cw_4.gone(sq_wave1_f3, "sq_wave1_f3", false, "")
    if sq == sq_wave1_f4:
        return cw_5.gone(sq_wave1_f4, "sq_wave1_f4", false, "")
    if sq == sq_wave2_f1:
        return cw_6.gone(sq_wave2_f1, "sq_wave2_f1", false, "")
    if sq == sq_wave2_f2:
        return cw_7.gone(sq_wave2_f2, "sq_wave2_f2", false, "")
    if sq == sq_wave2_f3:
        return cw_8.gone(sq_wave2_f3, "sq_wave2_f3", false, "")
    if sq == sq_wave2_f4:
        return cw_9.gone(sq_wave2_f4, "sq_wave2_f4", false, "")
    if sq == sq_wave3_f1:
        return cw_10.gone(sq_wave3_f1, "sq_wave3_f1", false, "")
    if sq == sq_wave3_f2:
        return cw_11.gone(sq_wave3_f2, "sq_wave3_f2", false, "")
    if sq == sq_wave3_f3:
        return cw_12.gone(sq_wave3_f3, "sq_wave3_f3", false, "")
    if sq == sq_wave3_f4:
        return cw_13.gone(sq_wave3_f4, "sq_wave3_f4", false, "")
    if sq == sq_wave3_f5:
        return cw_14.gone(sq_wave3_f5, "sq_wave3_f5", false, "")
    if sq == sq_wave4_f1:
        return cw_15.gone(sq_wave4_f1, "sq_wave4_f1", false, "")
    if sq == sq_wave4_f2:
        return cw_16.gone(sq_wave4_f2, "sq_wave4_f2", false, "")
    if sq == sq_wave4_f3:
        return cw_17.gone(sq_wave4_f3, "sq_wave4_f3", false, "")
    if sq == sq_wave4_f4:
        return cw_18.gone(sq_wave4_f4, "sq_wave4_f4", false, "")
    if sq == sq_wave4_f5:
        return cw_19.gone(sq_wave4_f5, "sq_wave4_f5", false, "")
    if sq == sq_wave4_f6:
        return cw_20.gone(sq_wave4_f6, "sq_wave4_f6", false, "")
    if sq == sq_int1_f1:
        return cw_21.gone(sq_int1_f1, "sq_int1_f1", false, "")
    if sq == sq_int1_f2:
        return cw_22.gone(sq_int1_f2, "sq_int1_f2", false, "")
    if sq == sq_int1_f3:
        return cw_23.gone(sq_int1_f3, "sq_int1_f3", false, "")
    if sq == sq_int1_f4:
        return cw_24.gone(sq_int1_f4, "sq_int1_f4", false, "")
    if sq == sq_int1_f5:
        return cw_25.gone(sq_int1_f5, "sq_int1_f5", false, "")
    if sq == sq_int2_f1:
        return cw_26.gone(sq_int2_f1, "sq_int2_f1", false, "")
    if sq == sq_int2_f2:
        return cw_27.gone(sq_int2_f2, "sq_int2_f2", false, "")
    if sq == sq_int2_f3:
        return cw_28.gone(sq_int2_f3, "sq_int2_f3", false, "")
    if sq == sq_int2_f4:
        return cw_29.gone(sq_int2_f4, "sq_int2_f4", false, "")
    if sq == sq_int2_f5:
        return cw_30.gone(sq_int2_f5, "sq_int2_f5", false, "")
    if sq == sq_int2_f6:
        return cw_31.gone(sq_int2_f6, "sq_int2_f6", false, "")
    if sq == sq_follow_f1:
        return cw_32.gone(sq_follow_f1, "sq_follow_f1", true, "in the last fight of this world, before its end")
    if sq == sq_follow_f2:
        return cw_33.gone(sq_follow_f2, "sq_follow_f2", true, "in the last fight of this world, before its end")
    if sq == sq_follow_f3:
        return cw_34.gone(sq_follow_f3, "sq_follow_f3", true, "in the last fight of this world, before its end")
    if sq == sq_follow_f4:
        return cw_35.gone(sq_follow_f4, "sq_follow_f4", true, "in the last fight of this world, before its end")
    if sq == sq_follow_f5:
        return cw_36.gone(sq_follow_f5, "sq_follow_f5", true, "in the last fight of this world, before its end")
    if sq == sq_follow_f6:
        return cw_37.gone(sq_follow_f6, "sq_follow_f6", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_wave0_f1, "sq_wave0_f1", false, "") or held
        held = cw_1.observe(sq_wave0_f2, "sq_wave0_f2", false, "") or held
        held = cw_2.observe(sq_wave1_f1, "sq_wave1_f1", false, "") or held
        held = cw_3.observe(sq_wave1_f2, "sq_wave1_f2", false, "") or held
        held = cw_4.observe(sq_wave1_f3, "sq_wave1_f3", false, "") or held
        held = cw_5.observe(sq_wave1_f4, "sq_wave1_f4", false, "") or held
        held = cw_6.observe(sq_wave2_f1, "sq_wave2_f1", false, "") or held
        held = cw_7.observe(sq_wave2_f2, "sq_wave2_f2", false, "") or held
        held = cw_8.observe(sq_wave2_f3, "sq_wave2_f3", false, "") or held
        held = cw_9.observe(sq_wave2_f4, "sq_wave2_f4", false, "") or held
        held = cw_10.observe(sq_wave3_f1, "sq_wave3_f1", false, "") or held
        held = cw_11.observe(sq_wave3_f2, "sq_wave3_f2", false, "") or held
        held = cw_12.observe(sq_wave3_f3, "sq_wave3_f3", false, "") or held
        held = cw_13.observe(sq_wave3_f4, "sq_wave3_f4", false, "") or held
        held = cw_14.observe(sq_wave3_f5, "sq_wave3_f5", false, "") or held
        held = cw_15.observe(sq_wave4_f1, "sq_wave4_f1", false, "") or held
        held = cw_16.observe(sq_wave4_f2, "sq_wave4_f2", false, "") or held
        held = cw_17.observe(sq_wave4_f3, "sq_wave4_f3", false, "") or held
        held = cw_18.observe(sq_wave4_f4, "sq_wave4_f4", false, "") or held
        held = cw_19.observe(sq_wave4_f5, "sq_wave4_f5", false, "") or held
        held = cw_20.observe(sq_wave4_f6, "sq_wave4_f6", false, "") or held
        held = cw_21.observe(sq_int1_f1, "sq_int1_f1", false, "") or held
        held = cw_22.observe(sq_int1_f2, "sq_int1_f2", false, "") or held
        held = cw_23.observe(sq_int1_f3, "sq_int1_f3", false, "") or held
        held = cw_24.observe(sq_int1_f4, "sq_int1_f4", false, "") or held
        held = cw_25.observe(sq_int1_f5, "sq_int1_f5", false, "") or held
        held = cw_26.observe(sq_int2_f1, "sq_int2_f1", false, "") or held
        held = cw_27.observe(sq_int2_f2, "sq_int2_f2", false, "") or held
        held = cw_28.observe(sq_int2_f3, "sq_int2_f3", false, "") or held
        held = cw_29.observe(sq_int2_f4, "sq_int2_f4", false, "") or held
        held = cw_30.observe(sq_int2_f5, "sq_int2_f5", false, "") or held
        held = cw_31.observe(sq_int2_f6, "sq_int2_f6", false, "") or held
        held = cw_32.observe(sq_follow_f1, "sq_follow_f1", true, "in the last fight of this world, before its end") or held
        held = cw_33.observe(sq_follow_f2, "sq_follow_f2", true, "in the last fight of this world, before its end") or held
        held = cw_34.observe(sq_follow_f3, "sq_follow_f3", true, "in the last fight of this world, before its end") or held
        held = cw_35.observe(sq_follow_f4, "sq_follow_f4", true, "in the last fight of this world, before its end") or held
        held = cw_36.observe(sq_follow_f5, "sq_follow_f5", true, "in the last fight of this world, before its end") or held
        held = cw_37.observe(sq_follow_f6, "sq_follow_f6", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_venus_m05_vault: no squad report from the game yet in this world: waits hold")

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

def begin_defend():
    sc_defend.wake()

script sc_defend():
    fight([sq_wave0_f1, sq_wave0_f2], [])
    fight([sq_wave1_f1, sq_wave1_f2, sq_wave1_f3, sq_wave1_f4], [])
    fight([sq_wave2_f1, sq_wave2_f2, sq_wave2_f3, sq_wave2_f4], [])
    fight([sq_wave3_f1, sq_wave3_f2, sq_wave3_f3, sq_wave3_f4, sq_wave3_f5], [])
    fight([sq_wave4_f1, sq_wave4_f2, sq_wave4_f3, sq_wave4_f4, sq_wave4_f5, sq_wave4_f6], [])
    defend_done = true

def defended():
    return defend_done

def begin_kill():
    sc_kill.wake()

script sc_kill():
    pt_ambush1.reset()
    sleep_until(pt_ambush1.is_triggered())
    fight([sq_int1_f1, sq_int1_f2, sq_int1_f3, sq_int1_f4, sq_int1_f5], [])
    pt_ambush2.reset()
    sleep_until(pt_ambush2.is_triggered())
    fight([sq_int2_f1, sq_int2_f2, sq_int2_f3, sq_int2_f4, sq_int2_f5, sq_int2_f6], [])
    sleep_until(pm_follow_up.test_any_inside())
    fight([sq_follow_f1, sq_follow_f2, sq_follow_f3, sq_follow_f4, sq_follow_f5, sq_follow_f6], [])
    kill_done = true

def kill_cleared():
    return kill_done
