# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_helium\quest_helium\bundle_45b25feb.es
#
# The ball: the bundle 0x45b25feb (slice set 8; no name found for it). Written: 19 squads (the
# Taken thrall, Taken and Hive wizard squads and the two bosses). The six groups and their order
# are ours (inferred from the names; the floors' triggers are not waited on). Not written: the
# bundle's chest and spawn objects, the Taken effect device, the Hive announce sequence, the floor
# triggers and their volumes, the boss cell member, the seven wizard prefabs, the four thrall
# squad groups, the firing areas, the action point, the kill volume, the ball location and the AI
# objective: nothing says what places them.

@activity_bundle(0x45b25feb)
bool ball_done = false
squad sq_taken_thrall00
squad sq_taken00
squad sq_taken01
squad sq_taken01a
squad sq_taken_thrall01
squad sq_taken_thrall02
squad sq_taken_wizard00
squad sq_hive_wizard00
squad sq_taken_wizard01
squad sq_hive_wizard01
squad sq_taken_thrall03
squad sq_taken_thrall04
squad sq_taken_wizard02
squad sq_hive_wizard03
squad sq_taken_thrall05
squad sq_taken_wizard04
squad sq_taken_wizard05
squad sq_taken_thrall_boss
squad sq_hive_major_wizard_boss
objective helium_ai_objective
quest_helium_squadwait cw_0
quest_helium_squadwait cw_1
quest_helium_squadwait cw_2
quest_helium_squadwait cw_3
quest_helium_squadwait cw_4
quest_helium_squadwait cw_5
quest_helium_squadwait cw_6
quest_helium_squadwait cw_7
quest_helium_squadwait cw_8
quest_helium_squadwait cw_9
quest_helium_squadwait cw_10
quest_helium_squadwait cw_11
quest_helium_squadwait cw_12
quest_helium_squadwait cw_13
quest_helium_squadwait cw_14
quest_helium_squadwait cw_15
quest_helium_squadwait cw_16
quest_helium_squadwait cw_17
quest_helium_squadwait cw_18

def arm_squad(sq):
    sq.set_objective(helium_ai_objective)

# The wait on a squad (ours, see quest_helium_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_taken_thrall00:
        cw_0.mark()
    if sq == sq_taken00:
        cw_1.mark()
    if sq == sq_taken01:
        cw_2.mark()
    if sq == sq_taken01a:
        cw_3.mark()
    if sq == sq_taken_thrall01:
        cw_4.mark()
    if sq == sq_taken_thrall02:
        cw_5.mark()
    if sq == sq_taken_wizard00:
        cw_6.mark()
    if sq == sq_hive_wizard00:
        cw_7.mark()
    if sq == sq_taken_wizard01:
        cw_8.mark()
    if sq == sq_hive_wizard01:
        cw_9.mark()
    if sq == sq_taken_thrall03:
        cw_10.mark()
    if sq == sq_taken_thrall04:
        cw_11.mark()
    if sq == sq_taken_wizard02:
        cw_12.mark()
    if sq == sq_hive_wizard03:
        cw_13.mark()
    if sq == sq_taken_thrall05:
        cw_14.mark()
    if sq == sq_taken_wizard04:
        cw_15.mark()
    if sq == sq_taken_wizard05:
        cw_16.mark()
    if sq == sq_taken_thrall_boss:
        cw_17.mark()
    if sq == sq_hive_major_wizard_boss:
        cw_18.mark()
    pass

def squad_gone(sq):
    if sq == sq_taken_thrall00:
        return cw_0.gone(sq_taken_thrall00, "sq_taken_thrall00", false, "")
    if sq == sq_taken00:
        return cw_1.gone(sq_taken00, "sq_taken00", false, "")
    if sq == sq_taken01:
        return cw_2.gone(sq_taken01, "sq_taken01", false, "")
    if sq == sq_taken01a:
        return cw_3.gone(sq_taken01a, "sq_taken01a", false, "")
    if sq == sq_taken_thrall01:
        return cw_4.gone(sq_taken_thrall01, "sq_taken_thrall01", false, "")
    if sq == sq_taken_thrall02:
        return cw_5.gone(sq_taken_thrall02, "sq_taken_thrall02", false, "")
    if sq == sq_taken_wizard00:
        return cw_6.gone(sq_taken_wizard00, "sq_taken_wizard00", false, "")
    if sq == sq_hive_wizard00:
        return cw_7.gone(sq_hive_wizard00, "sq_hive_wizard00", false, "")
    if sq == sq_taken_wizard01:
        return cw_8.gone(sq_taken_wizard01, "sq_taken_wizard01", false, "")
    if sq == sq_hive_wizard01:
        return cw_9.gone(sq_hive_wizard01, "sq_hive_wizard01", false, "")
    if sq == sq_taken_thrall03:
        return cw_10.gone(sq_taken_thrall03, "sq_taken_thrall03", false, "")
    if sq == sq_taken_thrall04:
        return cw_11.gone(sq_taken_thrall04, "sq_taken_thrall04", false, "")
    if sq == sq_taken_wizard02:
        return cw_12.gone(sq_taken_wizard02, "sq_taken_wizard02", false, "")
    if sq == sq_hive_wizard03:
        return cw_13.gone(sq_hive_wizard03, "sq_hive_wizard03", false, "")
    if sq == sq_taken_thrall05:
        return cw_14.gone(sq_taken_thrall05, "sq_taken_thrall05", true, "in the last fight of this world, before its end")
    if sq == sq_taken_wizard04:
        return cw_15.gone(sq_taken_wizard04, "sq_taken_wizard04", true, "in the last fight of this world, before its end")
    if sq == sq_taken_wizard05:
        return cw_16.gone(sq_taken_wizard05, "sq_taken_wizard05", true, "in the last fight of this world, before its end")
    if sq == sq_taken_thrall_boss:
        return cw_17.gone(sq_taken_thrall_boss, "sq_taken_thrall_boss", true, "in the last fight of this world, before its end")
    if sq == sq_hive_major_wizard_boss:
        return cw_18.gone(sq_hive_major_wizard_boss, "sq_hive_major_wizard_boss", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_taken_thrall00, "sq_taken_thrall00", false, "") or held
        held = cw_1.observe(sq_taken00, "sq_taken00", false, "") or held
        held = cw_2.observe(sq_taken01, "sq_taken01", false, "") or held
        held = cw_3.observe(sq_taken01a, "sq_taken01a", false, "") or held
        held = cw_4.observe(sq_taken_thrall01, "sq_taken_thrall01", false, "") or held
        held = cw_5.observe(sq_taken_thrall02, "sq_taken_thrall02", false, "") or held
        held = cw_6.observe(sq_taken_wizard00, "sq_taken_wizard00", false, "") or held
        held = cw_7.observe(sq_hive_wizard00, "sq_hive_wizard00", false, "") or held
        held = cw_8.observe(sq_taken_wizard01, "sq_taken_wizard01", false, "") or held
        held = cw_9.observe(sq_hive_wizard01, "sq_hive_wizard01", false, "") or held
        held = cw_10.observe(sq_taken_thrall03, "sq_taken_thrall03", false, "") or held
        held = cw_11.observe(sq_taken_thrall04, "sq_taken_thrall04", false, "") or held
        held = cw_12.observe(sq_taken_wizard02, "sq_taken_wizard02", false, "") or held
        held = cw_13.observe(sq_hive_wizard03, "sq_hive_wizard03", false, "") or held
        held = cw_14.observe(sq_taken_thrall05, "sq_taken_thrall05", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_taken_wizard04, "sq_taken_wizard04", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_taken_wizard05, "sq_taken_wizard05", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_taken_thrall_boss, "sq_taken_thrall_boss", true, "in the last fight of this world, before its end") or held
        held = cw_18.observe(sq_hive_major_wizard_boss, "sq_hive_major_wizard_boss", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_helium: no squad report from the game yet in this world: waits hold")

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

def begin_ball():
    sc_ball.wake()

script sc_ball():
    place_squads([sq_taken_thrall00, sq_taken00], [])
    sleep_until(squads_dead([sq_taken_thrall00, sq_taken00], []))
    place_squads([sq_taken01, sq_taken01a, sq_taken_thrall01, sq_taken_thrall02], [])
    sleep_until(squads_dead([sq_taken01, sq_taken01a, sq_taken_thrall01, sq_taken_thrall02], []))
    place_squads([sq_taken_wizard00, sq_hive_wizard00, sq_taken_wizard01, sq_hive_wizard01], [])
    sleep_until(squads_dead([sq_taken_wizard00, sq_hive_wizard00, sq_taken_wizard01, sq_hive_wizard01], []))
    place_squads([sq_taken_thrall03, sq_taken_thrall04, sq_taken_wizard02, sq_hive_wizard03], [])
    sleep_until(squads_dead([sq_taken_thrall03, sq_taken_thrall04, sq_taken_wizard02, sq_hive_wizard03], []))
    place_squads([sq_taken_thrall05, sq_taken_wizard04, sq_taken_wizard05], [])
    sleep_until(squads_dead([sq_taken_thrall05, sq_taken_wizard04, sq_taken_wizard05], []))
    place_squads([sq_taken_thrall_boss, sq_hive_major_wizard_boss], [])
    sleep_until(squads_dead([sq_taken_thrall_boss, sq_hive_major_wizard_boss], []))
    ball_done = true

def ball_cleared():
    return ball_done
