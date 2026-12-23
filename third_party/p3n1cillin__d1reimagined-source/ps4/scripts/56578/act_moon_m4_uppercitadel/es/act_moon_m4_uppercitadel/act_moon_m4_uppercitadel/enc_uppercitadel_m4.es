# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m4_uppercitadel\act_moon_m4_uppercitadel\enc_uppercitadel_m4.es
#
# The Upper Citadel: the encounter of phase_m4_uppercitadel and phase_m4_uppercitadel_darkness, in
# the bundle enc_uppercitadel_m4 (slice set 96). The overlook's anchor (with a knight) and
# supports, the chain room's anchor (with a wizard), melee and support squads and its four waves,
# and the sword prefab (sp_shared_uppercitadel_simple and the encounter's AI objectives are not
# written). Authored from the row names; the order, and which squads come at which volume, are
# ours (the rows say neither). Not written: the doors and gate locks (objects), the relic
# container (om_relic_container and its volume), the wizard's spawn performance, the kill volumes,
# the squad groups (the rows list no children), the overlook exit volume and the sword's shatter
# hop-on.

@activity_bundle("enc_uppercitadel_m4")
bool overlook_done = false
bool chainroom_done = false
trigger_volume tv_chainroom_enter
player_trigger pt_chainroom_enter bind(tv_chainroom_enter)
trigger_volume tv_chainroom_pool_approach
player_trigger pt_chainroom_pool_approach bind(tv_chainroom_pool_approach)
squad sq_overlook_anchor1
squad sq_overlook_support1
squad sq_overlook_support3
squad sq_overlook_support4
squad sq_chainroom_anchor1
squad sq_chainroom_melee1
squad sq_chainroom_melee2
squad sq_chainroom_support1
squad sq_chainroom_support2
squad sq_chainroom_support3
squad sq_chainroom_support4
squad sq_chainroom_wave0_melee1
squad sq_chainroom_wave0_melee2
squad sq_chainroom_wave0_melee3
squad sq_chainroom_wave0_melee4
squad sq_chainroom_wave0_melee5
squad sq_chainroom_wave0_support1
squad sq_chainroom_wave0_support2
squad sq_chainroom_wave0_support3
squad sq_chainroom_wave0_support4
squad sq_chainroom_wave1_major1
squad sq_chainroom_wave1_melee1
squad sq_chainroom_wave1_melee2
squad sq_chainroom_wave1_melee3
squad sq_chainroom_wave2_major1
squad sq_chainroom_wave2_support1
squad sq_chainroom_wave2_support2
squad sq_chainroom_wave2_support3
squad sq_chainroom_wave3_major1
squad sq_chainroom_wave3_melee1
squad sq_chainroom_wave3_melee2
squad sq_chainroom_wave3_melee3
squad sq_chainroom_wave3_support1
squad sq_chainroom_wave3_support2
squad sq_chainroom_wave3_support3
object o_gate_lock01
object o_gate_lock02
object o_gate_lock03
act_moon_m4_uppercitadel_relic pf_sword_relic
act_moon_m4_uppercitadel_squadwait cw_0
act_moon_m4_uppercitadel_squadwait cw_1
act_moon_m4_uppercitadel_squadwait cw_2
act_moon_m4_uppercitadel_squadwait cw_3
act_moon_m4_uppercitadel_squadwait cw_4
act_moon_m4_uppercitadel_squadwait cw_5
act_moon_m4_uppercitadel_squadwait cw_6
act_moon_m4_uppercitadel_squadwait cw_7
act_moon_m4_uppercitadel_squadwait cw_8
act_moon_m4_uppercitadel_squadwait cw_9
act_moon_m4_uppercitadel_squadwait cw_10
act_moon_m4_uppercitadel_squadwait cw_11
act_moon_m4_uppercitadel_squadwait cw_12
act_moon_m4_uppercitadel_squadwait cw_13
act_moon_m4_uppercitadel_squadwait cw_14
act_moon_m4_uppercitadel_squadwait cw_15
act_moon_m4_uppercitadel_squadwait cw_16
act_moon_m4_uppercitadel_squadwait cw_17
act_moon_m4_uppercitadel_squadwait cw_18
act_moon_m4_uppercitadel_squadwait cw_19
act_moon_m4_uppercitadel_squadwait cw_20
act_moon_m4_uppercitadel_squadwait cw_21
act_moon_m4_uppercitadel_squadwait cw_22
act_moon_m4_uppercitadel_squadwait cw_23
act_moon_m4_uppercitadel_squadwait cw_24
act_moon_m4_uppercitadel_squadwait cw_25
act_moon_m4_uppercitadel_squadwait cw_26
act_moon_m4_uppercitadel_squadwait cw_27
act_moon_m4_uppercitadel_squadwait cw_28
act_moon_m4_uppercitadel_squadwait cw_29
act_moon_m4_uppercitadel_squadwait cw_30
act_moon_m4_uppercitadel_squadwait cw_31
act_moon_m4_uppercitadel_squadwait cw_32
act_moon_m4_uppercitadel_squadwait cw_33
act_moon_m4_uppercitadel_squadwait cw_34

def arm_squad(sq):
    pass

# The wait on a squad (ours, see act_moon_m4_uppercitadel_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_overlook_anchor1:
        cw_0.mark()
    if sq == sq_overlook_support1:
        cw_1.mark()
    if sq == sq_overlook_support3:
        cw_2.mark()
    if sq == sq_overlook_support4:
        cw_3.mark()
    if sq == sq_chainroom_anchor1:
        cw_4.mark()
    if sq == sq_chainroom_melee1:
        cw_5.mark()
    if sq == sq_chainroom_melee2:
        cw_6.mark()
    if sq == sq_chainroom_support1:
        cw_7.mark()
    if sq == sq_chainroom_support2:
        cw_8.mark()
    if sq == sq_chainroom_support3:
        cw_9.mark()
    if sq == sq_chainroom_support4:
        cw_10.mark()
    if sq == sq_chainroom_wave0_melee1:
        cw_11.mark()
    if sq == sq_chainroom_wave0_melee2:
        cw_12.mark()
    if sq == sq_chainroom_wave0_melee3:
        cw_13.mark()
    if sq == sq_chainroom_wave0_melee4:
        cw_14.mark()
    if sq == sq_chainroom_wave0_melee5:
        cw_15.mark()
    if sq == sq_chainroom_wave0_support1:
        cw_16.mark()
    if sq == sq_chainroom_wave0_support2:
        cw_17.mark()
    if sq == sq_chainroom_wave0_support3:
        cw_18.mark()
    if sq == sq_chainroom_wave0_support4:
        cw_19.mark()
    if sq == sq_chainroom_wave1_major1:
        cw_20.mark()
    if sq == sq_chainroom_wave1_melee1:
        cw_21.mark()
    if sq == sq_chainroom_wave1_melee2:
        cw_22.mark()
    if sq == sq_chainroom_wave1_melee3:
        cw_23.mark()
    if sq == sq_chainroom_wave2_major1:
        cw_24.mark()
    if sq == sq_chainroom_wave2_support1:
        cw_25.mark()
    if sq == sq_chainroom_wave2_support2:
        cw_26.mark()
    if sq == sq_chainroom_wave2_support3:
        cw_27.mark()
    if sq == sq_chainroom_wave3_major1:
        cw_28.mark()
    if sq == sq_chainroom_wave3_melee1:
        cw_29.mark()
    if sq == sq_chainroom_wave3_melee2:
        cw_30.mark()
    if sq == sq_chainroom_wave3_melee3:
        cw_31.mark()
    if sq == sq_chainroom_wave3_support1:
        cw_32.mark()
    if sq == sq_chainroom_wave3_support2:
        cw_33.mark()
    if sq == sq_chainroom_wave3_support3:
        cw_34.mark()
    pass

def squad_gone(sq):
    if sq == sq_overlook_anchor1:
        return cw_0.gone(sq_overlook_anchor1, "sq_overlook_anchor1", false, "")
    if sq == sq_overlook_support1:
        return cw_1.gone(sq_overlook_support1, "sq_overlook_support1", false, "")
    if sq == sq_overlook_support3:
        return cw_2.gone(sq_overlook_support3, "sq_overlook_support3", false, "")
    if sq == sq_overlook_support4:
        return cw_3.gone(sq_overlook_support4, "sq_overlook_support4", false, "")
    if sq == sq_chainroom_anchor1:
        return cw_4.gone(sq_chainroom_anchor1, "sq_chainroom_anchor1", false, "")
    if sq == sq_chainroom_melee1:
        return cw_5.gone(sq_chainroom_melee1, "sq_chainroom_melee1", false, "")
    if sq == sq_chainroom_melee2:
        return cw_6.gone(sq_chainroom_melee2, "sq_chainroom_melee2", false, "")
    if sq == sq_chainroom_support1:
        return cw_7.gone(sq_chainroom_support1, "sq_chainroom_support1", false, "")
    if sq == sq_chainroom_support2:
        return cw_8.gone(sq_chainroom_support2, "sq_chainroom_support2", false, "")
    if sq == sq_chainroom_support3:
        return cw_9.gone(sq_chainroom_support3, "sq_chainroom_support3", false, "")
    if sq == sq_chainroom_support4:
        return cw_10.gone(sq_chainroom_support4, "sq_chainroom_support4", false, "")
    if sq == sq_chainroom_wave0_melee1:
        return cw_11.gone(sq_chainroom_wave0_melee1, "sq_chainroom_wave0_melee1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_melee2:
        return cw_12.gone(sq_chainroom_wave0_melee2, "sq_chainroom_wave0_melee2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_melee3:
        return cw_13.gone(sq_chainroom_wave0_melee3, "sq_chainroom_wave0_melee3", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_melee4:
        return cw_14.gone(sq_chainroom_wave0_melee4, "sq_chainroom_wave0_melee4", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_melee5:
        return cw_15.gone(sq_chainroom_wave0_melee5, "sq_chainroom_wave0_melee5", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_support1:
        return cw_16.gone(sq_chainroom_wave0_support1, "sq_chainroom_wave0_support1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_support2:
        return cw_17.gone(sq_chainroom_wave0_support2, "sq_chainroom_wave0_support2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_support3:
        return cw_18.gone(sq_chainroom_wave0_support3, "sq_chainroom_wave0_support3", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave0_support4:
        return cw_19.gone(sq_chainroom_wave0_support4, "sq_chainroom_wave0_support4", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave1_major1:
        return cw_20.gone(sq_chainroom_wave1_major1, "sq_chainroom_wave1_major1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave1_melee1:
        return cw_21.gone(sq_chainroom_wave1_melee1, "sq_chainroom_wave1_melee1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave1_melee2:
        return cw_22.gone(sq_chainroom_wave1_melee2, "sq_chainroom_wave1_melee2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave1_melee3:
        return cw_23.gone(sq_chainroom_wave1_melee3, "sq_chainroom_wave1_melee3", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave2_major1:
        return cw_24.gone(sq_chainroom_wave2_major1, "sq_chainroom_wave2_major1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave2_support1:
        return cw_25.gone(sq_chainroom_wave2_support1, "sq_chainroom_wave2_support1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave2_support2:
        return cw_26.gone(sq_chainroom_wave2_support2, "sq_chainroom_wave2_support2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave2_support3:
        return cw_27.gone(sq_chainroom_wave2_support3, "sq_chainroom_wave2_support3", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_major1:
        return cw_28.gone(sq_chainroom_wave3_major1, "sq_chainroom_wave3_major1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_melee1:
        return cw_29.gone(sq_chainroom_wave3_melee1, "sq_chainroom_wave3_melee1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_melee2:
        return cw_30.gone(sq_chainroom_wave3_melee2, "sq_chainroom_wave3_melee2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_melee3:
        return cw_31.gone(sq_chainroom_wave3_melee3, "sq_chainroom_wave3_melee3", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_support1:
        return cw_32.gone(sq_chainroom_wave3_support1, "sq_chainroom_wave3_support1", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_support2:
        return cw_33.gone(sq_chainroom_wave3_support2, "sq_chainroom_wave3_support2", true, "in the last fight of this world, before its end")
    if sq == sq_chainroom_wave3_support3:
        return cw_34.gone(sq_chainroom_wave3_support3, "sq_chainroom_wave3_support3", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_overlook_anchor1, "sq_overlook_anchor1", false, "") or held
        held = cw_1.observe(sq_overlook_support1, "sq_overlook_support1", false, "") or held
        held = cw_2.observe(sq_overlook_support3, "sq_overlook_support3", false, "") or held
        held = cw_3.observe(sq_overlook_support4, "sq_overlook_support4", false, "") or held
        held = cw_4.observe(sq_chainroom_anchor1, "sq_chainroom_anchor1", false, "") or held
        held = cw_5.observe(sq_chainroom_melee1, "sq_chainroom_melee1", false, "") or held
        held = cw_6.observe(sq_chainroom_melee2, "sq_chainroom_melee2", false, "") or held
        held = cw_7.observe(sq_chainroom_support1, "sq_chainroom_support1", false, "") or held
        held = cw_8.observe(sq_chainroom_support2, "sq_chainroom_support2", false, "") or held
        held = cw_9.observe(sq_chainroom_support3, "sq_chainroom_support3", false, "") or held
        held = cw_10.observe(sq_chainroom_support4, "sq_chainroom_support4", false, "") or held
        held = cw_11.observe(sq_chainroom_wave0_melee1, "sq_chainroom_wave0_melee1", true, "in the last fight of this world, before its end") or held
        held = cw_12.observe(sq_chainroom_wave0_melee2, "sq_chainroom_wave0_melee2", true, "in the last fight of this world, before its end") or held
        held = cw_13.observe(sq_chainroom_wave0_melee3, "sq_chainroom_wave0_melee3", true, "in the last fight of this world, before its end") or held
        held = cw_14.observe(sq_chainroom_wave0_melee4, "sq_chainroom_wave0_melee4", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_chainroom_wave0_melee5, "sq_chainroom_wave0_melee5", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_chainroom_wave0_support1, "sq_chainroom_wave0_support1", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_chainroom_wave0_support2, "sq_chainroom_wave0_support2", true, "in the last fight of this world, before its end") or held
        held = cw_18.observe(sq_chainroom_wave0_support3, "sq_chainroom_wave0_support3", true, "in the last fight of this world, before its end") or held
        held = cw_19.observe(sq_chainroom_wave0_support4, "sq_chainroom_wave0_support4", true, "in the last fight of this world, before its end") or held
        held = cw_20.observe(sq_chainroom_wave1_major1, "sq_chainroom_wave1_major1", true, "in the last fight of this world, before its end") or held
        held = cw_21.observe(sq_chainroom_wave1_melee1, "sq_chainroom_wave1_melee1", true, "in the last fight of this world, before its end") or held
        held = cw_22.observe(sq_chainroom_wave1_melee2, "sq_chainroom_wave1_melee2", true, "in the last fight of this world, before its end") or held
        held = cw_23.observe(sq_chainroom_wave1_melee3, "sq_chainroom_wave1_melee3", true, "in the last fight of this world, before its end") or held
        held = cw_24.observe(sq_chainroom_wave2_major1, "sq_chainroom_wave2_major1", true, "in the last fight of this world, before its end") or held
        held = cw_25.observe(sq_chainroom_wave2_support1, "sq_chainroom_wave2_support1", true, "in the last fight of this world, before its end") or held
        held = cw_26.observe(sq_chainroom_wave2_support2, "sq_chainroom_wave2_support2", true, "in the last fight of this world, before its end") or held
        held = cw_27.observe(sq_chainroom_wave2_support3, "sq_chainroom_wave2_support3", true, "in the last fight of this world, before its end") or held
        held = cw_28.observe(sq_chainroom_wave3_major1, "sq_chainroom_wave3_major1", true, "in the last fight of this world, before its end") or held
        held = cw_29.observe(sq_chainroom_wave3_melee1, "sq_chainroom_wave3_melee1", true, "in the last fight of this world, before its end") or held
        held = cw_30.observe(sq_chainroom_wave3_melee2, "sq_chainroom_wave3_melee2", true, "in the last fight of this world, before its end") or held
        held = cw_31.observe(sq_chainroom_wave3_melee3, "sq_chainroom_wave3_melee3", true, "in the last fight of this world, before its end") or held
        held = cw_32.observe(sq_chainroom_wave3_support1, "sq_chainroom_wave3_support1", true, "in the last fight of this world, before its end") or held
        held = cw_33.observe(sq_chainroom_wave3_support2, "sq_chainroom_wave3_support2", true, "in the last fight of this world, before its end") or held
        held = cw_34.observe(sq_chainroom_wave3_support3, "sq_chainroom_wave3_support3", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_moon_m4_uppercitadel: no squad report from the game yet in this world: waits hold")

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

# stand-in (ours): opened when the area's objective starts; the trigger is not in the rows
def open_doors():
    o_gate_lock01.create()
    o_gate_lock01.set_device_position(1)
    o_gate_lock02.create()
    o_gate_lock02.set_device_position(1)
    o_gate_lock03.create()
    o_gate_lock03.set_device_position(1)

def begin_overlook():
    sc_overlook.wake()

script sc_overlook():
    fight([sq_overlook_anchor1, sq_overlook_support1, sq_overlook_support3, sq_overlook_support4], [])
    overlook_done = true

def overlook_cleared():
    return overlook_done

def arm_relic():
    pf_sword_relic.arm()

def begin_chainroom():
    sc_chainroom.wake()

# The room's own squads at its entry, then the four waves once the party is at the pool.
script sc_chainroom():
    pt_chainroom_enter.reset()
    sleep_until(pt_chainroom_enter.is_triggered())
    fight([sq_chainroom_anchor1, sq_chainroom_melee1, sq_chainroom_melee2, sq_chainroom_support1, sq_chainroom_support2, sq_chainroom_support3, sq_chainroom_support4], [])
    pt_chainroom_pool_approach.reset()
    sleep_until(pt_chainroom_pool_approach.is_triggered())
    fight([sq_chainroom_wave0_melee1, sq_chainroom_wave0_melee2, sq_chainroom_wave0_melee3, sq_chainroom_wave0_melee4, sq_chainroom_wave0_melee5, sq_chainroom_wave0_support1, sq_chainroom_wave0_support2, sq_chainroom_wave0_support3, sq_chainroom_wave0_support4], [])
    fight([sq_chainroom_wave1_major1, sq_chainroom_wave1_melee1, sq_chainroom_wave1_melee2, sq_chainroom_wave1_melee3], [])
    fight([sq_chainroom_wave2_major1, sq_chainroom_wave2_support1, sq_chainroom_wave2_support2, sq_chainroom_wave2_support3], [])
    fight([sq_chainroom_wave3_major1, sq_chainroom_wave3_melee1, sq_chainroom_wave3_melee2, sq_chainroom_wave3_melee3, sq_chainroom_wave3_support1, sq_chainroom_wave3_support2, sq_chainroom_wave3_support3], [])
    chainroom_done = true

def chainroom_cleared():
    return chainroom_done
