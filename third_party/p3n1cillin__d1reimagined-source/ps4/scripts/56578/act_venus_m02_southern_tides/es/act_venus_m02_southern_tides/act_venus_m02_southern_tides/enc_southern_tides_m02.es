# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m02_southern_tides\act_venus_m02_southern_tides\enc_southern_tides_m02.es
#
# Southern Tides: the encounter of phase01 and phase02, in the bundle enc_southern_tides_m02
# (slice set 168). Nine Fallen squads and two dropships (with pilots), eight Vex cloud squads
# (with pilots), and four waves of Vex (the fourth with a hydra). Authored from the row names; the
# order, and which squads belong to which objective, are ours (the rows say neither). Not written:
# the dynamic and explosive candy objects, the firing areas and their influencers, the squad
# groups (the rows list no children), the follow task (obj_southern_tides_m02__follow_vex_task),
# the bubble and drop monitors, the dropships' control-point sets and the kill volumes.

@activity_bundle("enc_southern_tides_m02")
bool secure_done = false
bool defend_done = false
trigger_volume tv_fallen_fallback01
player_trigger pt_fallen_fallback01 bind(tv_fallen_fallback01)
trigger_volume tv_fallen_fallback02
player_trigger pt_fallen_fallback02 bind(tv_fallen_fallback02)
squad sq_vexcloud_gate1
squad sq_vexcloud_gate2
squad sq_vexcloud_center
squad sq_vexcloud_dome1
squad sq_vexcloud_dome2
squad sq_vexcloud_square
squad sq_vexcloud_round
squad sq_vexcloud_ruins
objective obj_southern_tides_m02
squad sq_fallen01
squad sq_fallen02
squad sq_fallen03
squad sq_fallen04
squad sq_fallen_dropship1
squad sq_fallen05
squad sq_fallen06
squad sq_fallen07
squad sq_fallen08
squad sq_fallen09
squad sq_fallen_dropship2
squad sq_wave1_v1
squad sq_wave1_v2
squad sq_wave1_v3
squad sq_wave1_v4
squad sq_wave1_v5
squad sq_wave2_v1
squad sq_wave2_v2
squad sq_wave2_v3
squad sq_wave2_v4
squad sq_wave2_v5
squad sq_wave2_v6
squad sq_wave2_v7
squad sq_wave2_v8
squad sq_wave3_v1
squad sq_wave3_v2
squad sq_wave3_v3
squad sq_wave3_v4
squad sq_wave3_v5
squad sq_wave3_v6
squad sq_wave3_v7
squad sq_wave3_v8
squad sq_wave4_v1
squad sq_wave4_v2
squad sq_wave4_v3
squad sq_wave4_v4
squad sq_wave4_v5
squad sq_wave4_v6
act_venus_m02_southern_tides_squadwait cw_0
act_venus_m02_southern_tides_squadwait cw_1
act_venus_m02_southern_tides_squadwait cw_2
act_venus_m02_southern_tides_squadwait cw_3
act_venus_m02_southern_tides_squadwait cw_4
act_venus_m02_southern_tides_squadwait cw_5
act_venus_m02_southern_tides_squadwait cw_6
act_venus_m02_southern_tides_squadwait cw_7
act_venus_m02_southern_tides_squadwait cw_8
act_venus_m02_southern_tides_squadwait cw_9
act_venus_m02_southern_tides_squadwait cw_10
act_venus_m02_southern_tides_squadwait cw_11
act_venus_m02_southern_tides_squadwait cw_12
act_venus_m02_southern_tides_squadwait cw_13
act_venus_m02_southern_tides_squadwait cw_14
act_venus_m02_southern_tides_squadwait cw_15
act_venus_m02_southern_tides_squadwait cw_16
act_venus_m02_southern_tides_squadwait cw_17
act_venus_m02_southern_tides_squadwait cw_18
act_venus_m02_southern_tides_squadwait cw_19
act_venus_m02_southern_tides_squadwait cw_20
act_venus_m02_southern_tides_squadwait cw_21
act_venus_m02_southern_tides_squadwait cw_22
act_venus_m02_southern_tides_squadwait cw_23
act_venus_m02_southern_tides_squadwait cw_24
act_venus_m02_southern_tides_squadwait cw_25
act_venus_m02_southern_tides_squadwait cw_26
act_venus_m02_southern_tides_squadwait cw_27
act_venus_m02_southern_tides_squadwait cw_28
act_venus_m02_southern_tides_squadwait cw_29
act_venus_m02_southern_tides_squadwait cw_30
act_venus_m02_southern_tides_squadwait cw_31
act_venus_m02_southern_tides_squadwait cw_32
act_venus_m02_southern_tides_squadwait cw_33
act_venus_m02_southern_tides_squadwait cw_34
act_venus_m02_southern_tides_squadwait cw_35
act_venus_m02_southern_tides_squadwait cw_36
act_venus_m02_southern_tides_squadwait cw_37

def arm_squad(sq):
    sq.set_objective(obj_southern_tides_m02)

# The wait on a squad (ours, see act_venus_m02_southern_tides_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_fallen01:
        cw_0.mark()
    if sq == sq_fallen02:
        cw_1.mark()
    if sq == sq_fallen03:
        cw_2.mark()
    if sq == sq_fallen04:
        cw_3.mark()
    if sq == sq_fallen_dropship1:
        cw_4.mark()
    if sq == sq_fallen05:
        cw_5.mark()
    if sq == sq_fallen06:
        cw_6.mark()
    if sq == sq_fallen07:
        cw_7.mark()
    if sq == sq_fallen08:
        cw_8.mark()
    if sq == sq_fallen09:
        cw_9.mark()
    if sq == sq_fallen_dropship2:
        cw_10.mark()
    if sq == sq_wave1_v1:
        cw_11.mark()
    if sq == sq_wave1_v2:
        cw_12.mark()
    if sq == sq_wave1_v3:
        cw_13.mark()
    if sq == sq_wave1_v4:
        cw_14.mark()
    if sq == sq_wave1_v5:
        cw_15.mark()
    if sq == sq_wave2_v1:
        cw_16.mark()
    if sq == sq_wave2_v2:
        cw_17.mark()
    if sq == sq_wave2_v3:
        cw_18.mark()
    if sq == sq_wave2_v4:
        cw_19.mark()
    if sq == sq_wave2_v5:
        cw_20.mark()
    if sq == sq_wave2_v6:
        cw_21.mark()
    if sq == sq_wave2_v7:
        cw_22.mark()
    if sq == sq_wave2_v8:
        cw_23.mark()
    if sq == sq_wave3_v1:
        cw_24.mark()
    if sq == sq_wave3_v2:
        cw_25.mark()
    if sq == sq_wave3_v3:
        cw_26.mark()
    if sq == sq_wave3_v4:
        cw_27.mark()
    if sq == sq_wave3_v5:
        cw_28.mark()
    if sq == sq_wave3_v6:
        cw_29.mark()
    if sq == sq_wave3_v7:
        cw_30.mark()
    if sq == sq_wave3_v8:
        cw_31.mark()
    if sq == sq_wave4_v1:
        cw_32.mark()
    if sq == sq_wave4_v2:
        cw_33.mark()
    if sq == sq_wave4_v3:
        cw_34.mark()
    if sq == sq_wave4_v4:
        cw_35.mark()
    if sq == sq_wave4_v5:
        cw_36.mark()
    if sq == sq_wave4_v6:
        cw_37.mark()
    pass

def squad_gone(sq):
    if sq == sq_fallen01:
        return cw_0.gone(sq_fallen01, "sq_fallen01", false, "")
    if sq == sq_fallen02:
        return cw_1.gone(sq_fallen02, "sq_fallen02", false, "")
    if sq == sq_fallen03:
        return cw_2.gone(sq_fallen03, "sq_fallen03", false, "")
    if sq == sq_fallen04:
        return cw_3.gone(sq_fallen04, "sq_fallen04", false, "")
    if sq == sq_fallen_dropship1:
        return cw_4.skip("sq_fallen_dropship1")
    if sq == sq_fallen05:
        return cw_5.gone(sq_fallen05, "sq_fallen05", false, "")
    if sq == sq_fallen06:
        return cw_6.gone(sq_fallen06, "sq_fallen06", false, "")
    if sq == sq_fallen07:
        return cw_7.gone(sq_fallen07, "sq_fallen07", false, "")
    if sq == sq_fallen08:
        return cw_8.gone(sq_fallen08, "sq_fallen08", false, "")
    if sq == sq_fallen09:
        return cw_9.gone(sq_fallen09, "sq_fallen09", false, "")
    if sq == sq_fallen_dropship2:
        return cw_10.skip("sq_fallen_dropship2")
    if sq == sq_wave1_v1:
        return cw_11.gone(sq_wave1_v1, "sq_wave1_v1", true, "in the last fight of this world, before its end")
    if sq == sq_wave1_v2:
        return cw_12.gone(sq_wave1_v2, "sq_wave1_v2", true, "in the last fight of this world, before its end")
    if sq == sq_wave1_v3:
        return cw_13.gone(sq_wave1_v3, "sq_wave1_v3", true, "in the last fight of this world, before its end")
    if sq == sq_wave1_v4:
        return cw_14.gone(sq_wave1_v4, "sq_wave1_v4", true, "in the last fight of this world, before its end")
    if sq == sq_wave1_v5:
        return cw_15.gone(sq_wave1_v5, "sq_wave1_v5", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v1:
        return cw_16.gone(sq_wave2_v1, "sq_wave2_v1", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v2:
        return cw_17.gone(sq_wave2_v2, "sq_wave2_v2", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v3:
        return cw_18.gone(sq_wave2_v3, "sq_wave2_v3", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v4:
        return cw_19.gone(sq_wave2_v4, "sq_wave2_v4", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v5:
        return cw_20.gone(sq_wave2_v5, "sq_wave2_v5", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v6:
        return cw_21.gone(sq_wave2_v6, "sq_wave2_v6", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v7:
        return cw_22.gone(sq_wave2_v7, "sq_wave2_v7", true, "in the last fight of this world, before its end")
    if sq == sq_wave2_v8:
        return cw_23.gone(sq_wave2_v8, "sq_wave2_v8", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v1:
        return cw_24.gone(sq_wave3_v1, "sq_wave3_v1", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v2:
        return cw_25.gone(sq_wave3_v2, "sq_wave3_v2", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v3:
        return cw_26.gone(sq_wave3_v3, "sq_wave3_v3", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v4:
        return cw_27.gone(sq_wave3_v4, "sq_wave3_v4", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v5:
        return cw_28.gone(sq_wave3_v5, "sq_wave3_v5", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v6:
        return cw_29.gone(sq_wave3_v6, "sq_wave3_v6", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v7:
        return cw_30.gone(sq_wave3_v7, "sq_wave3_v7", true, "in the last fight of this world, before its end")
    if sq == sq_wave3_v8:
        return cw_31.gone(sq_wave3_v8, "sq_wave3_v8", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v1:
        return cw_32.gone(sq_wave4_v1, "sq_wave4_v1", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v2:
        return cw_33.gone(sq_wave4_v2, "sq_wave4_v2", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v3:
        return cw_34.gone(sq_wave4_v3, "sq_wave4_v3", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v4:
        return cw_35.gone(sq_wave4_v4, "sq_wave4_v4", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v5:
        return cw_36.gone(sq_wave4_v5, "sq_wave4_v5", true, "in the last fight of this world, before its end")
    if sq == sq_wave4_v6:
        return cw_37.gone(sq_wave4_v6, "sq_wave4_v6", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_fallen01, "sq_fallen01", false, "") or held
        held = cw_1.observe(sq_fallen02, "sq_fallen02", false, "") or held
        held = cw_2.observe(sq_fallen03, "sq_fallen03", false, "") or held
        held = cw_3.observe(sq_fallen04, "sq_fallen04", false, "") or held
        held = cw_5.observe(sq_fallen05, "sq_fallen05", false, "") or held
        held = cw_6.observe(sq_fallen06, "sq_fallen06", false, "") or held
        held = cw_7.observe(sq_fallen07, "sq_fallen07", false, "") or held
        held = cw_8.observe(sq_fallen08, "sq_fallen08", false, "") or held
        held = cw_9.observe(sq_fallen09, "sq_fallen09", false, "") or held
        held = cw_11.observe(sq_wave1_v1, "sq_wave1_v1", true, "in the last fight of this world, before its end") or held
        held = cw_12.observe(sq_wave1_v2, "sq_wave1_v2", true, "in the last fight of this world, before its end") or held
        held = cw_13.observe(sq_wave1_v3, "sq_wave1_v3", true, "in the last fight of this world, before its end") or held
        held = cw_14.observe(sq_wave1_v4, "sq_wave1_v4", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_wave1_v5, "sq_wave1_v5", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_wave2_v1, "sq_wave2_v1", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_wave2_v2, "sq_wave2_v2", true, "in the last fight of this world, before its end") or held
        held = cw_18.observe(sq_wave2_v3, "sq_wave2_v3", true, "in the last fight of this world, before its end") or held
        held = cw_19.observe(sq_wave2_v4, "sq_wave2_v4", true, "in the last fight of this world, before its end") or held
        held = cw_20.observe(sq_wave2_v5, "sq_wave2_v5", true, "in the last fight of this world, before its end") or held
        held = cw_21.observe(sq_wave2_v6, "sq_wave2_v6", true, "in the last fight of this world, before its end") or held
        held = cw_22.observe(sq_wave2_v7, "sq_wave2_v7", true, "in the last fight of this world, before its end") or held
        held = cw_23.observe(sq_wave2_v8, "sq_wave2_v8", true, "in the last fight of this world, before its end") or held
        held = cw_24.observe(sq_wave3_v1, "sq_wave3_v1", true, "in the last fight of this world, before its end") or held
        held = cw_25.observe(sq_wave3_v2, "sq_wave3_v2", true, "in the last fight of this world, before its end") or held
        held = cw_26.observe(sq_wave3_v3, "sq_wave3_v3", true, "in the last fight of this world, before its end") or held
        held = cw_27.observe(sq_wave3_v4, "sq_wave3_v4", true, "in the last fight of this world, before its end") or held
        held = cw_28.observe(sq_wave3_v5, "sq_wave3_v5", true, "in the last fight of this world, before its end") or held
        held = cw_29.observe(sq_wave3_v6, "sq_wave3_v6", true, "in the last fight of this world, before its end") or held
        held = cw_30.observe(sq_wave3_v7, "sq_wave3_v7", true, "in the last fight of this world, before its end") or held
        held = cw_31.observe(sq_wave3_v8, "sq_wave3_v8", true, "in the last fight of this world, before its end") or held
        held = cw_32.observe(sq_wave4_v1, "sq_wave4_v1", true, "in the last fight of this world, before its end") or held
        held = cw_33.observe(sq_wave4_v2, "sq_wave4_v2", true, "in the last fight of this world, before its end") or held
        held = cw_34.observe(sq_wave4_v3, "sq_wave4_v3", true, "in the last fight of this world, before its end") or held
        held = cw_35.observe(sq_wave4_v4, "sq_wave4_v4", true, "in the last fight of this world, before its end") or held
        held = cw_36.observe(sq_wave4_v5, "sq_wave4_v5", true, "in the last fight of this world, before its end") or held
        held = cw_37.observe(sq_wave4_v6, "sq_wave4_v6", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_venus_m02_southern_tides: no squad report from the game yet in this world: waits hold")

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

def begin_follow():
    sc_follow.wake()

script sc_follow():
    place_squads([sq_vexcloud_gate1, sq_vexcloud_gate2, sq_vexcloud_center, sq_vexcloud_dome1, sq_vexcloud_dome2, sq_vexcloud_square, sq_vexcloud_round, sq_vexcloud_ruins], [])

def begin_secure():
    sc_secure.wake()

# The Fallen in three groups, the second and third once the party is at a fallback volume.
script sc_secure():
    fight([sq_fallen01, sq_fallen02, sq_fallen03, sq_fallen04, sq_fallen_dropship1], [])
    pt_fallen_fallback01.reset()
    sleep_until(pt_fallen_fallback01.is_triggered())
    fight([sq_fallen05, sq_fallen06, sq_fallen07], [])
    pt_fallen_fallback02.reset()
    sleep_until(pt_fallen_fallback02.is_triggered())
    fight([sq_fallen08, sq_fallen09, sq_fallen_dropship2], [])
    secure_done = true

def secured():
    return secure_done

def begin_defend():
    sc_defend.wake()

script sc_defend():
    fight([sq_wave1_v1, sq_wave1_v2, sq_wave1_v3, sq_wave1_v4, sq_wave1_v5], [])
    fight([sq_wave2_v1, sq_wave2_v2, sq_wave2_v3, sq_wave2_v4, sq_wave2_v5, sq_wave2_v6, sq_wave2_v7, sq_wave2_v8], [])
    fight([sq_wave3_v1, sq_wave3_v2, sq_wave3_v3, sq_wave3_v4, sq_wave3_v5, sq_wave3_v6, sq_wave3_v7, sq_wave3_v8], [])
    fight([sq_wave4_v1, sq_wave4_v2, sq_wave4_v3, sq_wave4_v4, sq_wave4_v5, sq_wave4_v6], [])
    defend_done = true

def defended():
    return defend_done
