# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m06_ketch\act_venus_m06_ketch\enc_ketch_m06.es
#
# The ketch: the encounter of phase_ketch_goto_throne and phase_ketch_kill_captain, in the bundle
# enc_ketch_m06 (slice set 88). The equipment, hall and control squads (the control room's anchor,
# servitor and two side squads), the throne's squads and the captain (squad sq_throne_captain,
# member __captain) with his dregs, shanks and vandals. Authored from the row names; the order,
# and which squads come at which volume, are ours (the rows say neither). Not written: the candy
# objects (explosive), the squad groups (the rows list no children), the spawn volumes
# (pt_spawn01, pt_spawn02) and the encounter's AI objective.

@activity_bundle("enc_ketch_m06")
bool throne_done = false
trigger_volume tv_hall
player_trigger pt_hall bind(tv_hall)
trigger_volume tv_right_mc
player_trigger pt_right_mc bind(tv_right_mc)
trigger_volume tv_left_mc
player_trigger pt_left_mc bind(tv_left_mc)
trigger_volume tv_front_throne
player_trigger pt_front_throne bind(tv_front_throne)
trigger_volume tv_throne
player_trigger pt_throne bind(tv_throne)
squad_member sq_throne_captain__captain
squad sq_equipment01
squad sq_equipment02
squad sq_equipment03
objective obj_ketch_m06
squad sq_hall_dregs
squad sq_hall_vandals
squad sq_control_anchor
squad sq_control01
squad sq_control02
squad sq_control03
squad sq_control_servitor
squad sq_control_right_mc
squad sq_control_left_mc
squad sq_throne_front
squad sq_throne_back
squad sq_throne_captain
squad sq_captain_dreg01
squad sq_captain_dreg02
squad sq_captain_shanks01
squad sq_captain_shanks02
squad sq_captain_vandals
act_venus_m06_ketch_squadwait cw_0
act_venus_m06_ketch_squadwait cw_1
act_venus_m06_ketch_squadwait cw_2
act_venus_m06_ketch_squadwait cw_3
act_venus_m06_ketch_squadwait cw_4
act_venus_m06_ketch_squadwait cw_5
act_venus_m06_ketch_squadwait cw_6
act_venus_m06_ketch_squadwait cw_7
act_venus_m06_ketch_squadwait cw_8
act_venus_m06_ketch_squadwait cw_9
act_venus_m06_ketch_squadwait cw_10
act_venus_m06_ketch_squadwait cw_11
act_venus_m06_ketch_squadwait cw_12
act_venus_m06_ketch_squadwait cw_13
act_venus_m06_ketch_squadwait cw_14
act_venus_m06_ketch_squadwait cw_15
act_venus_m06_ketch_squadwait cw_16
act_venus_m06_ketch_squadwait cw_17
act_venus_m06_ketch_squadwait cw_18

def arm_squad(sq):
    sq.set_objective(obj_ketch_m06)

# The wait on a squad (ours, see act_venus_m06_ketch_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_equipment01:
        cw_0.mark()
    if sq == sq_equipment02:
        cw_1.mark()
    if sq == sq_equipment03:
        cw_2.mark()
    if sq == sq_hall_dregs:
        cw_3.mark()
    if sq == sq_hall_vandals:
        cw_4.mark()
    if sq == sq_control_anchor:
        cw_5.mark()
    if sq == sq_control01:
        cw_6.mark()
    if sq == sq_control02:
        cw_7.mark()
    if sq == sq_control03:
        cw_8.mark()
    if sq == sq_control_servitor:
        cw_9.mark()
    if sq == sq_control_right_mc:
        cw_10.mark()
    if sq == sq_control_left_mc:
        cw_11.mark()
    if sq == sq_throne_front:
        cw_12.mark()
    if sq == sq_throne_back:
        cw_13.mark()
    if sq == sq_captain_dreg01:
        cw_14.mark()
    if sq == sq_captain_dreg02:
        cw_15.mark()
    if sq == sq_captain_shanks01:
        cw_16.mark()
    if sq == sq_captain_shanks02:
        cw_17.mark()
    if sq == sq_captain_vandals:
        cw_18.mark()
    pass

def squad_gone(sq):
    if sq == sq_equipment01:
        return cw_0.gone(sq_equipment01, "sq_equipment01", false, "")
    if sq == sq_equipment02:
        return cw_1.gone(sq_equipment02, "sq_equipment02", false, "")
    if sq == sq_equipment03:
        return cw_2.gone(sq_equipment03, "sq_equipment03", false, "")
    if sq == sq_hall_dregs:
        return cw_3.gone(sq_hall_dregs, "sq_hall_dregs", false, "")
    if sq == sq_hall_vandals:
        return cw_4.gone(sq_hall_vandals, "sq_hall_vandals", false, "")
    if sq == sq_control_anchor:
        return cw_5.gone(sq_control_anchor, "sq_control_anchor", false, "")
    if sq == sq_control01:
        return cw_6.gone(sq_control01, "sq_control01", false, "")
    if sq == sq_control02:
        return cw_7.gone(sq_control02, "sq_control02", false, "")
    if sq == sq_control03:
        return cw_8.gone(sq_control03, "sq_control03", false, "")
    if sq == sq_control_servitor:
        return cw_9.gone(sq_control_servitor, "sq_control_servitor", false, "")
    if sq == sq_control_right_mc:
        return cw_10.gone(sq_control_right_mc, "sq_control_right_mc", false, "")
    if sq == sq_control_left_mc:
        return cw_11.gone(sq_control_left_mc, "sq_control_left_mc", false, "")
    if sq == sq_throne_front:
        return cw_12.gone(sq_throne_front, "sq_throne_front", false, "")
    if sq == sq_throne_back:
        return cw_13.gone(sq_throne_back, "sq_throne_back", false, "")
    if sq == sq_captain_dreg01:
        return cw_14.gone(sq_captain_dreg01, "sq_captain_dreg01", true, "in the last fight of this world, before its end")
    if sq == sq_captain_dreg02:
        return cw_15.gone(sq_captain_dreg02, "sq_captain_dreg02", true, "in the last fight of this world, before its end")
    if sq == sq_captain_shanks01:
        return cw_16.gone(sq_captain_shanks01, "sq_captain_shanks01", true, "in the last fight of this world, before its end")
    if sq == sq_captain_shanks02:
        return cw_17.gone(sq_captain_shanks02, "sq_captain_shanks02", true, "in the last fight of this world, before its end")
    if sq == sq_captain_vandals:
        return cw_18.gone(sq_captain_vandals, "sq_captain_vandals", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_equipment01, "sq_equipment01", false, "") or held
        held = cw_1.observe(sq_equipment02, "sq_equipment02", false, "") or held
        held = cw_2.observe(sq_equipment03, "sq_equipment03", false, "") or held
        held = cw_3.observe(sq_hall_dregs, "sq_hall_dregs", false, "") or held
        held = cw_4.observe(sq_hall_vandals, "sq_hall_vandals", false, "") or held
        held = cw_5.observe(sq_control_anchor, "sq_control_anchor", false, "") or held
        held = cw_6.observe(sq_control01, "sq_control01", false, "") or held
        held = cw_7.observe(sq_control02, "sq_control02", false, "") or held
        held = cw_8.observe(sq_control03, "sq_control03", false, "") or held
        held = cw_9.observe(sq_control_servitor, "sq_control_servitor", false, "") or held
        held = cw_10.observe(sq_control_right_mc, "sq_control_right_mc", false, "") or held
        held = cw_11.observe(sq_control_left_mc, "sq_control_left_mc", false, "") or held
        held = cw_12.observe(sq_throne_front, "sq_throne_front", false, "") or held
        held = cw_13.observe(sq_throne_back, "sq_throne_back", false, "") or held
        held = cw_14.observe(sq_captain_dreg01, "sq_captain_dreg01", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_captain_dreg02, "sq_captain_dreg02", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_captain_shanks01, "sq_captain_shanks01", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_captain_shanks02, "sq_captain_shanks02", true, "in the last fight of this world, before its end") or held
        held = cw_18.observe(sq_captain_vandals, "sq_captain_vandals", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_venus_m06_ketch: no squad report from the game yet in this world: waits hold")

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

def begin_approach():
    sc_approach.wake()

script sc_approach():
    fight([sq_equipment01, sq_equipment02, sq_equipment03], [])
    pt_hall.reset()
    sleep_until(pt_hall.is_triggered())
    place_squads([sq_hall_dregs, sq_hall_vandals, sq_control_anchor, sq_control01, sq_control02, sq_control03], [])
    arm_squad(sq_control_servitor)
    sq_control_servitor.set_task("0x2CC3F813")  # ours (name match)
    carry_mark(sq_control_servitor)
    sq_control_servitor.place()
    sleep_until(squads_dead([sq_hall_dregs, sq_hall_vandals, sq_control_anchor, sq_control01, sq_control02, sq_control03, sq_control_servitor], []))
    pt_right_mc.reset()
    sleep_until(pt_right_mc.is_triggered())
    fight([sq_control_right_mc], [])
    pt_left_mc.reset()
    sleep_until(pt_left_mc.is_triggered())
    fight([sq_control_left_mc], [])

def begin_throne():
    sc_throne.wake()

script sc_throne():
    pt_front_throne.reset()
    sleep_until(pt_front_throne.is_triggered())
    place_squads([sq_throne_front], [])
    arm_squad(sq_throne_back)
    sq_throne_back.set_task("0xA054CB6B")  # ours (name match)
    carry_mark(sq_throne_back)
    sq_throne_back.place()
    sleep_until(squads_dead([sq_throne_front, sq_throne_back], []))
    pt_throne.reset()
    sleep_until(pt_throne.is_triggered())
    place_squads([sq_throne_captain, sq_captain_dreg01, sq_captain_dreg02, sq_captain_shanks01, sq_captain_shanks02, sq_captain_vandals], [])
    wait_fall(sq_throne_captain__captain)
    sleep_until(squads_dead([sq_captain_dreg01, sq_captain_dreg02, sq_captain_shanks01, sq_captain_shanks02, sq_captain_vandals], []))
    throne_done = true

def captain_dead():
    return throne_done
