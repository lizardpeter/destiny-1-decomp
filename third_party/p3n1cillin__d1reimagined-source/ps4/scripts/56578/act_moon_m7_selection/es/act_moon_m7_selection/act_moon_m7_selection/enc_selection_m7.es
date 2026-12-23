# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m7_selection\act_moon_m7_selection\enc_selection_m7.es
#
# The selection chamber: the bundle enc_selection_m7 (slice set 80). Written: the left and right
# twist troopers (sq_twist_left_trooper, sq_twist_right_trooper), the squads one run of the live
# capture serves. Written, ours (the capture serves none of them; the grouping is read from the
# row names): the arena squads (the four wizards with their major wizard actors, the four knights,
# thralls and troopers and the two minion troopers), placed together when the party enters the
# Crota volume, then the oversoul prefab's squad (sp_specops_oversoul.sq_oversoul) once they are
# dead. Stand-in: which actor is Crota and what kills him is not in our data. Not written: the
# rest of the bundle (the twist knights and troopers, the hall's knights and troopers, the cave,
# the deck and its ogre, the boss objective obj_selection_m7_boss, the Crota thrall spawns, the
# flame sequences, the enforcers, the oversoul's crystal, darkness and cast objects, the triggers
# and monitors): one run of the live capture does not serve them and what places them is not in
# the rows.

@activity_bundle("enc_selection_m7")
bool arena_done = false
squad sq_twist_left_trooper
squad sq_twist_right_trooper
squad sq_arena_a_wizard_a
squad sq_arena_a_wizard_b
squad sq_arena_a_wizard_c
squad sq_arena_a_wizard_d
squad sq_arena_a_knight_a
squad sq_arena_a_knight_b
squad sq_arena_a_knight_c
squad sq_arena_a_knight_d
squad sq_arena_a_thrall_a
squad sq_arena_a_thrall_b
squad sq_arena_a_thrall_c
squad sq_arena_a_thrall_d
squad sq_arena_a_trooper_a
squad sq_arena_a_trooper_b
squad sq_arena_a_trooper_c
squad sq_arena_a_trooper_d
squad sq_arena_minion_trooper_a
squad sq_arena_minion_trooper_b
act_moon_m7_selection_oversoul sp_specops_oversoul
act_moon_m7_selection_squadwait cw_0
act_moon_m7_selection_squadwait cw_1
act_moon_m7_selection_squadwait cw_2
act_moon_m7_selection_squadwait cw_3
act_moon_m7_selection_squadwait cw_4
act_moon_m7_selection_squadwait cw_5
act_moon_m7_selection_squadwait cw_6
act_moon_m7_selection_squadwait cw_7
act_moon_m7_selection_squadwait cw_8
act_moon_m7_selection_squadwait cw_9
act_moon_m7_selection_squadwait cw_10
act_moon_m7_selection_squadwait cw_11
act_moon_m7_selection_squadwait cw_12
act_moon_m7_selection_squadwait cw_13
act_moon_m7_selection_squadwait cw_14
act_moon_m7_selection_squadwait cw_15
act_moon_m7_selection_squadwait cw_16
act_moon_m7_selection_squadwait cw_17

def arm_squad(sq):
    pass

# The wait on a squad (ours, see act_moon_m7_selection_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_arena_a_wizard_a:
        cw_0.mark()
    if sq == sq_arena_a_wizard_b:
        cw_1.mark()
    if sq == sq_arena_a_wizard_c:
        cw_2.mark()
    if sq == sq_arena_a_wizard_d:
        cw_3.mark()
    if sq == sq_arena_a_knight_a:
        cw_4.mark()
    if sq == sq_arena_a_knight_b:
        cw_5.mark()
    if sq == sq_arena_a_knight_c:
        cw_6.mark()
    if sq == sq_arena_a_knight_d:
        cw_7.mark()
    if sq == sq_arena_a_thrall_a:
        cw_8.mark()
    if sq == sq_arena_a_thrall_b:
        cw_9.mark()
    if sq == sq_arena_a_thrall_c:
        cw_10.mark()
    if sq == sq_arena_a_thrall_d:
        cw_11.mark()
    if sq == sq_arena_a_trooper_a:
        cw_12.mark()
    if sq == sq_arena_a_trooper_b:
        cw_13.mark()
    if sq == sq_arena_a_trooper_c:
        cw_14.mark()
    if sq == sq_arena_a_trooper_d:
        cw_15.mark()
    if sq == sq_arena_minion_trooper_a:
        cw_16.mark()
    if sq == sq_arena_minion_trooper_b:
        cw_17.mark()
    pass

def squad_gone(sq):
    if sq == sq_arena_a_wizard_a:
        return cw_0.gone(sq_arena_a_wizard_a, "sq_arena_a_wizard_a", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_wizard_b:
        return cw_1.gone(sq_arena_a_wizard_b, "sq_arena_a_wizard_b", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_wizard_c:
        return cw_2.gone(sq_arena_a_wizard_c, "sq_arena_a_wizard_c", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_wizard_d:
        return cw_3.gone(sq_arena_a_wizard_d, "sq_arena_a_wizard_d", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_knight_a:
        return cw_4.gone(sq_arena_a_knight_a, "sq_arena_a_knight_a", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_knight_b:
        return cw_5.gone(sq_arena_a_knight_b, "sq_arena_a_knight_b", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_knight_c:
        return cw_6.gone(sq_arena_a_knight_c, "sq_arena_a_knight_c", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_knight_d:
        return cw_7.gone(sq_arena_a_knight_d, "sq_arena_a_knight_d", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_thrall_a:
        return cw_8.gone(sq_arena_a_thrall_a, "sq_arena_a_thrall_a", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_thrall_b:
        return cw_9.gone(sq_arena_a_thrall_b, "sq_arena_a_thrall_b", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_thrall_c:
        return cw_10.gone(sq_arena_a_thrall_c, "sq_arena_a_thrall_c", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_thrall_d:
        return cw_11.gone(sq_arena_a_thrall_d, "sq_arena_a_thrall_d", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_trooper_a:
        return cw_12.gone(sq_arena_a_trooper_a, "sq_arena_a_trooper_a", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_trooper_b:
        return cw_13.gone(sq_arena_a_trooper_b, "sq_arena_a_trooper_b", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_trooper_c:
        return cw_14.gone(sq_arena_a_trooper_c, "sq_arena_a_trooper_c", true, "in the last fight of this world, before its end")
    if sq == sq_arena_a_trooper_d:
        return cw_15.gone(sq_arena_a_trooper_d, "sq_arena_a_trooper_d", true, "in the last fight of this world, before its end")
    if sq == sq_arena_minion_trooper_a:
        return cw_16.gone(sq_arena_minion_trooper_a, "sq_arena_minion_trooper_a", true, "in the last fight of this world, before its end")
    if sq == sq_arena_minion_trooper_b:
        return cw_17.gone(sq_arena_minion_trooper_b, "sq_arena_minion_trooper_b", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_arena_a_wizard_a, "sq_arena_a_wizard_a", true, "in the last fight of this world, before its end") or held
        held = cw_1.observe(sq_arena_a_wizard_b, "sq_arena_a_wizard_b", true, "in the last fight of this world, before its end") or held
        held = cw_2.observe(sq_arena_a_wizard_c, "sq_arena_a_wizard_c", true, "in the last fight of this world, before its end") or held
        held = cw_3.observe(sq_arena_a_wizard_d, "sq_arena_a_wizard_d", true, "in the last fight of this world, before its end") or held
        held = cw_4.observe(sq_arena_a_knight_a, "sq_arena_a_knight_a", true, "in the last fight of this world, before its end") or held
        held = cw_5.observe(sq_arena_a_knight_b, "sq_arena_a_knight_b", true, "in the last fight of this world, before its end") or held
        held = cw_6.observe(sq_arena_a_knight_c, "sq_arena_a_knight_c", true, "in the last fight of this world, before its end") or held
        held = cw_7.observe(sq_arena_a_knight_d, "sq_arena_a_knight_d", true, "in the last fight of this world, before its end") or held
        held = cw_8.observe(sq_arena_a_thrall_a, "sq_arena_a_thrall_a", true, "in the last fight of this world, before its end") or held
        held = cw_9.observe(sq_arena_a_thrall_b, "sq_arena_a_thrall_b", true, "in the last fight of this world, before its end") or held
        held = cw_10.observe(sq_arena_a_thrall_c, "sq_arena_a_thrall_c", true, "in the last fight of this world, before its end") or held
        held = cw_11.observe(sq_arena_a_thrall_d, "sq_arena_a_thrall_d", true, "in the last fight of this world, before its end") or held
        held = cw_12.observe(sq_arena_a_trooper_a, "sq_arena_a_trooper_a", true, "in the last fight of this world, before its end") or held
        held = cw_13.observe(sq_arena_a_trooper_b, "sq_arena_a_trooper_b", true, "in the last fight of this world, before its end") or held
        held = cw_14.observe(sq_arena_a_trooper_c, "sq_arena_a_trooper_c", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_arena_a_trooper_d, "sq_arena_a_trooper_d", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_arena_minion_trooper_a, "sq_arena_minion_trooper_a", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_arena_minion_trooper_b, "sq_arena_minion_trooper_b", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_moon_m7_selection: no squad report from the game yet in this world: waits hold")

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

def place_twist():
    place_squads([sq_twist_left_trooper, sq_twist_right_trooper], [])

def begin_arena():
    sc_arena.wake()

# Stand-in (ours): the arena squads, then the oversoul, are the fight; the capture shows neither, and which actor is Crota is not in our data.
script sc_arena():
    fight([sq_arena_a_wizard_a, sq_arena_a_wizard_b, sq_arena_a_wizard_c, sq_arena_a_wizard_d, sq_arena_a_knight_a, sq_arena_a_knight_b, sq_arena_a_knight_c, sq_arena_a_knight_d, sq_arena_a_thrall_a, sq_arena_a_thrall_b, sq_arena_a_thrall_c, sq_arena_a_thrall_d, sq_arena_a_trooper_a, sq_arena_a_trooper_b, sq_arena_a_trooper_c, sq_arena_a_trooper_d, sq_arena_minion_trooper_a, sq_arena_minion_trooper_b], [])
    sp_specops_oversoul.place_oversoul()
    sleep_until(sp_specops_oversoul.oversoul_dead())
    arena_done = true

def arena_cleared():
    return arena_done
