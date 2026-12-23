# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_souvenir\mission_souvenir\bundle_04c4619a.es
#
# The funeral and the bomb: the bundle 0x04c4619a (slice set 32; no name found for it). Written:
# the squads one run of the live capture shows change, in that order (the wizard, the catwalk,
# tower and pit patrols; then the Taken's snipers, bottom and thralls, the adds, the right and
# left squads, the tower squads, the back squads, the ogre and the centurion), the deathsinger
# chants objects, the Taken effect object, the five blights and the four teleport points. Not
# written: the Oryx and knight squads, the worshipper squads, the bouncer, the failure squads, the
# anchors, the hop-ons (tomb activated and teleport; no verb writes them), the performances, the
# battleship device and the tomb sequence: one run of the live capture does not show them change,
# or the language has no verb for them.

@activity_bundle(0x04c4619a)
bool funeral_done = false
bool bomb_done = false
object deathsinger_chants_a
object deathsinger_chants_b
object deathsinger_chants_c
object deathsinger_chants_d
object teleport_point
object teleport_point_1
object teleport_point_2
object teleport_point_3
squad taken_right_sniper_squad
squad taken_left_sniper_squad
squad taken_bottom_squad
squad taken_right_thrall_squad
squad taken_left_thrall_squad
squad taken_left_adds_squad
squad taken_right_adds_squad
squad taken_right_squad
squad taken_left_squad
squad taken_left_tower_squad
squad taken_right_tower_squad
squad taken_right_back_squad
squad taken_left_back_squad
squad ultra_ogre_squad
squad ultra_centurion_squad
squad wizard_squad
squad left_catwalk_patrol_squad
squad right_catwalk_patrol_squad
squad left_tower_patrol_squad
squad right_tower_patrol_squad
squad left_pit_patrol_squad
squad center_pit_patrol_squad
squad right_pit_patrol_squad
mission_souvenir_blight left_front_blight
mission_souvenir_blight right_front_blight
mission_souvenir_blight left_back_blight
mission_souvenir_blight right_back_blight
mission_souvenir_blight center_back_blight
mission_souvenir_taken_fx taken_fx_controller_lens
mission_souvenir_squadwait cw_0
mission_souvenir_squadwait cw_1
mission_souvenir_squadwait cw_2
mission_souvenir_squadwait cw_3
mission_souvenir_squadwait cw_4
mission_souvenir_squadwait cw_5
mission_souvenir_squadwait cw_6
mission_souvenir_squadwait cw_7
mission_souvenir_squadwait cw_8
mission_souvenir_squadwait cw_9
mission_souvenir_squadwait cw_10
mission_souvenir_squadwait cw_11
mission_souvenir_squadwait cw_12
mission_souvenir_squadwait cw_13
mission_souvenir_squadwait cw_14
mission_souvenir_squadwait cw_15
mission_souvenir_squadwait cw_16
mission_souvenir_squadwait cw_17
mission_souvenir_squadwait cw_18
mission_souvenir_squadwait cw_19
mission_souvenir_squadwait cw_20
mission_souvenir_squadwait cw_21
mission_souvenir_squadwait cw_22

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_souvenir_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == wizard_squad:
        cw_0.mark()
    if sq == left_catwalk_patrol_squad:
        cw_1.mark()
    if sq == right_catwalk_patrol_squad:
        cw_2.mark()
    if sq == left_tower_patrol_squad:
        cw_3.mark()
    if sq == right_tower_patrol_squad:
        cw_4.mark()
    if sq == left_pit_patrol_squad:
        cw_5.mark()
    if sq == center_pit_patrol_squad:
        cw_6.mark()
    if sq == right_pit_patrol_squad:
        cw_7.mark()
    if sq == taken_right_sniper_squad:
        cw_8.mark()
    if sq == taken_left_sniper_squad:
        cw_9.mark()
    if sq == taken_bottom_squad:
        cw_10.mark()
    if sq == taken_right_thrall_squad:
        cw_11.mark()
    if sq == taken_left_thrall_squad:
        cw_12.mark()
    if sq == taken_left_adds_squad:
        cw_13.mark()
    if sq == taken_right_adds_squad:
        cw_14.mark()
    if sq == taken_right_squad:
        cw_15.mark()
    if sq == taken_left_squad:
        cw_16.mark()
    if sq == taken_left_tower_squad:
        cw_17.mark()
    if sq == taken_right_tower_squad:
        cw_18.mark()
    if sq == taken_right_back_squad:
        cw_19.mark()
    if sq == taken_left_back_squad:
        cw_20.mark()
    if sq == ultra_ogre_squad:
        cw_21.mark()
    if sq == ultra_centurion_squad:
        cw_22.mark()
    pass

def squad_gone(sq):
    if sq == wizard_squad:
        return cw_0.gone(wizard_squad, "wizard_squad", false, "")
    if sq == left_catwalk_patrol_squad:
        return cw_1.gone(left_catwalk_patrol_squad, "left_catwalk_patrol_squad", false, "")
    if sq == right_catwalk_patrol_squad:
        return cw_2.gone(right_catwalk_patrol_squad, "right_catwalk_patrol_squad", false, "")
    if sq == left_tower_patrol_squad:
        return cw_3.gone(left_tower_patrol_squad, "left_tower_patrol_squad", false, "")
    if sq == right_tower_patrol_squad:
        return cw_4.gone(right_tower_patrol_squad, "right_tower_patrol_squad", false, "")
    if sq == left_pit_patrol_squad:
        return cw_5.gone(left_pit_patrol_squad, "left_pit_patrol_squad", false, "")
    if sq == center_pit_patrol_squad:
        return cw_6.gone(center_pit_patrol_squad, "center_pit_patrol_squad", false, "")
    if sq == right_pit_patrol_squad:
        return cw_7.gone(right_pit_patrol_squad, "right_pit_patrol_squad", false, "")
    if sq == taken_right_sniper_squad:
        return cw_8.gone(taken_right_sniper_squad, "taken_right_sniper_squad", false, "")
    if sq == taken_left_sniper_squad:
        return cw_9.gone(taken_left_sniper_squad, "taken_left_sniper_squad", false, "")
    if sq == taken_bottom_squad:
        return cw_10.gone(taken_bottom_squad, "taken_bottom_squad", false, "")
    if sq == taken_right_thrall_squad:
        return cw_11.gone(taken_right_thrall_squad, "taken_right_thrall_squad", false, "")
    if sq == taken_left_thrall_squad:
        return cw_12.gone(taken_left_thrall_squad, "taken_left_thrall_squad", false, "")
    if sq == taken_left_adds_squad:
        return cw_13.gone(taken_left_adds_squad, "taken_left_adds_squad", false, "")
    if sq == taken_right_adds_squad:
        return cw_14.gone(taken_right_adds_squad, "taken_right_adds_squad", false, "")
    if sq == taken_right_squad:
        return cw_15.gone(taken_right_squad, "taken_right_squad", false, "")
    if sq == taken_left_squad:
        return cw_16.gone(taken_left_squad, "taken_left_squad", false, "")
    if sq == taken_left_tower_squad:
        return cw_17.gone(taken_left_tower_squad, "taken_left_tower_squad", false, "")
    if sq == taken_right_tower_squad:
        return cw_18.gone(taken_right_tower_squad, "taken_right_tower_squad", false, "")
    if sq == taken_right_back_squad:
        return cw_19.gone(taken_right_back_squad, "taken_right_back_squad", true, "in the last fight of this world, before its end")
    if sq == taken_left_back_squad:
        return cw_20.gone(taken_left_back_squad, "taken_left_back_squad", true, "in the last fight of this world, before its end")
    if sq == ultra_ogre_squad:
        return cw_21.gone(ultra_ogre_squad, "ultra_ogre_squad", true, "in the last fight of this world, before its end")
    if sq == ultra_centurion_squad:
        return cw_22.gone(ultra_centurion_squad, "ultra_centurion_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(wizard_squad, "wizard_squad", false, "") or held
        held = cw_1.observe(left_catwalk_patrol_squad, "left_catwalk_patrol_squad", false, "") or held
        held = cw_2.observe(right_catwalk_patrol_squad, "right_catwalk_patrol_squad", false, "") or held
        held = cw_3.observe(left_tower_patrol_squad, "left_tower_patrol_squad", false, "") or held
        held = cw_4.observe(right_tower_patrol_squad, "right_tower_patrol_squad", false, "") or held
        held = cw_5.observe(left_pit_patrol_squad, "left_pit_patrol_squad", false, "") or held
        held = cw_6.observe(center_pit_patrol_squad, "center_pit_patrol_squad", false, "") or held
        held = cw_7.observe(right_pit_patrol_squad, "right_pit_patrol_squad", false, "") or held
        held = cw_8.observe(taken_right_sniper_squad, "taken_right_sniper_squad", false, "") or held
        held = cw_9.observe(taken_left_sniper_squad, "taken_left_sniper_squad", false, "") or held
        held = cw_10.observe(taken_bottom_squad, "taken_bottom_squad", false, "") or held
        held = cw_11.observe(taken_right_thrall_squad, "taken_right_thrall_squad", false, "") or held
        held = cw_12.observe(taken_left_thrall_squad, "taken_left_thrall_squad", false, "") or held
        held = cw_13.observe(taken_left_adds_squad, "taken_left_adds_squad", false, "") or held
        held = cw_14.observe(taken_right_adds_squad, "taken_right_adds_squad", false, "") or held
        held = cw_15.observe(taken_right_squad, "taken_right_squad", false, "") or held
        held = cw_16.observe(taken_left_squad, "taken_left_squad", false, "") or held
        held = cw_17.observe(taken_left_tower_squad, "taken_left_tower_squad", false, "") or held
        held = cw_18.observe(taken_right_tower_squad, "taken_right_tower_squad", false, "") or held
        held = cw_19.observe(taken_right_back_squad, "taken_right_back_squad", true, "in the last fight of this world, before its end") or held
        held = cw_20.observe(taken_left_back_squad, "taken_left_back_squad", true, "in the last fight of this world, before its end") or held
        held = cw_21.observe(ultra_ogre_squad, "ultra_ogre_squad", true, "in the last fight of this world, before its end") or held
        held = cw_22.observe(ultra_centurion_squad, "ultra_centurion_squad", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_souvenir: no squad report from the game yet in this world: waits hold")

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

def arm_chants():
    deathsinger_chants_a.create()
    deathsinger_chants_b.create()
    deathsinger_chants_c.create()
    deathsinger_chants_d.create()

def begin_funeral():
    sc_funeral.wake()

# The squads in the order one run of the live capture shows them change; the placement is ours, the order is capture.
script sc_funeral():
    place_squads([wizard_squad, left_catwalk_patrol_squad, right_catwalk_patrol_squad, left_tower_patrol_squad, right_tower_patrol_squad, left_pit_patrol_squad, center_pit_patrol_squad, right_pit_patrol_squad], [])
    sleep_until(squads_dead([wizard_squad, left_catwalk_patrol_squad, right_catwalk_patrol_squad, left_tower_patrol_squad, right_tower_patrol_squad, left_pit_patrol_squad, center_pit_patrol_squad, right_pit_patrol_squad], []))
    funeral_done = true

def funeral_cleared():
    return funeral_done

def arm_bomb():
    taken_fx_controller_lens.arm()
    left_front_blight.arm()
    right_front_blight.arm()
    left_back_blight.arm()
    right_back_blight.arm()
    center_back_blight.arm()

def begin_bomb():
    sc_bomb.wake()

# The Taken squads in the steps one run of the live capture shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_bomb():
    place_squads([taken_right_sniper_squad, taken_left_sniper_squad, taken_bottom_squad, taken_right_thrall_squad, taken_left_thrall_squad], [])
    sleep_until(squads_dead([taken_right_sniper_squad, taken_left_sniper_squad, taken_bottom_squad, taken_right_thrall_squad, taken_left_thrall_squad], []))
    place_squads([taken_left_adds_squad, taken_right_adds_squad], [])
    sleep_until(squads_dead([taken_left_adds_squad, taken_right_adds_squad], []))
    place_squads([taken_right_squad, taken_left_squad], [])
    sleep_until(squads_dead([taken_right_squad, taken_left_squad], []))
    place_squads([taken_left_tower_squad, taken_right_tower_squad], [])
    sleep_until(squads_dead([taken_left_tower_squad, taken_right_tower_squad], []))
    place_squads([taken_right_back_squad, taken_left_back_squad], [])
    sleep_until(squads_dead([taken_right_back_squad, taken_left_back_squad], []))
    place_squads([ultra_ogre_squad, ultra_centurion_squad], [])
    sleep_until(squads_dead([ultra_ogre_squad, ultra_centurion_squad], []))
    bomb_done = true

def bomb_cleared():
    return bomb_done

def arm_teleports():
    teleport_point.create()
    teleport_point_1.create()
    teleport_point_2.create()
    teleport_point_3.create()
