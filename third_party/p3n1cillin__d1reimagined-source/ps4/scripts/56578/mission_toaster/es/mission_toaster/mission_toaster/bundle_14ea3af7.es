# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_toaster\mission_toaster\bundle_14ea3af7.es
#
# The deck: the bundle 0x14ea3af7 (slice set 88; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 88, in eleven steps in that
# order (the guards and intruders in four steps, the Taken ultra, the first Fallen wave in two
# steps, the second wave's Cabal in two steps with the first Hive wave and its summon, then the
# second and third Hive waves). Not written: the blight objects and spawn points, the Taken effect
# object, the immune hop-on and filter, the defend objective and the kickoff, fallback and deck
# triggers, the summon squads of the second and third Hive waves: one run of the live capture does
# not show them change and what places them is not in the rows.

@activity_bundle(0x14ea3af7)
bool defence_done = false
squad guard1_squad
squad intruder1_squad
objective defend_objective
squad guard2_squad
squad guard7_squad
squad intruder2_squad
squad guard3_squad
squad guard4_squad
squad guard5_squad
squad guard6_squad
squad taken_ultra_squad
squad wave1_fallen1_squad
squad wave1_fallen2_squad
squad wave1_fallen3_squad
squad wave1_fallen4_squad
squad wave1_fallen5_squad
squad wave1_fallen6_squad
squad wave2_cabal1_squad
squad wave2_cabal3_squad
squad wave2_cabal4_squad
squad wave2_cabal2_squad
squad wave2_cabal5_squad
squad wave2_cabal6_squad
squad wave3_hive1_squad
squad wave3_hive1_summon_squad
squad wave3_hive2_squad
squad wave3_hive3_squad
mission_toaster_squadwait cw_0
mission_toaster_squadwait cw_1
mission_toaster_squadwait cw_2
mission_toaster_squadwait cw_3
mission_toaster_squadwait cw_4
mission_toaster_squadwait cw_5
mission_toaster_squadwait cw_6
mission_toaster_squadwait cw_7
mission_toaster_squadwait cw_8
mission_toaster_squadwait cw_9
mission_toaster_squadwait cw_10
mission_toaster_squadwait cw_11
mission_toaster_squadwait cw_12
mission_toaster_squadwait cw_13
mission_toaster_squadwait cw_14
mission_toaster_squadwait cw_15
mission_toaster_squadwait cw_16
mission_toaster_squadwait cw_17
mission_toaster_squadwait cw_18
mission_toaster_squadwait cw_19
mission_toaster_squadwait cw_20
mission_toaster_squadwait cw_21
mission_toaster_squadwait cw_22
mission_toaster_squadwait cw_23
mission_toaster_squadwait cw_24
mission_toaster_squadwait cw_25

def arm_squad(sq):
    sq.set_objective(defend_objective)

# The wait on a squad (ours, see mission_toaster_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == guard1_squad:
        cw_0.mark()
    if sq == intruder1_squad:
        cw_1.mark()
    if sq == guard2_squad:
        cw_2.mark()
    if sq == guard7_squad:
        cw_3.mark()
    if sq == intruder2_squad:
        cw_4.mark()
    if sq == guard3_squad:
        cw_5.mark()
    if sq == guard4_squad:
        cw_6.mark()
    if sq == guard5_squad:
        cw_7.mark()
    if sq == guard6_squad:
        cw_8.mark()
    if sq == taken_ultra_squad:
        cw_9.mark()
    if sq == wave1_fallen1_squad:
        cw_10.mark()
    if sq == wave1_fallen2_squad:
        cw_11.mark()
    if sq == wave1_fallen3_squad:
        cw_12.mark()
    if sq == wave1_fallen4_squad:
        cw_13.mark()
    if sq == wave1_fallen5_squad:
        cw_14.mark()
    if sq == wave1_fallen6_squad:
        cw_15.mark()
    if sq == wave2_cabal1_squad:
        cw_16.mark()
    if sq == wave2_cabal3_squad:
        cw_17.mark()
    if sq == wave2_cabal4_squad:
        cw_18.mark()
    if sq == wave2_cabal2_squad:
        cw_19.mark()
    if sq == wave2_cabal5_squad:
        cw_20.mark()
    if sq == wave2_cabal6_squad:
        cw_21.mark()
    if sq == wave3_hive1_squad:
        cw_22.mark()
    if sq == wave3_hive1_summon_squad:
        cw_23.mark()
    if sq == wave3_hive2_squad:
        cw_24.mark()
    if sq == wave3_hive3_squad:
        cw_25.mark()
    pass

def squad_gone(sq):
    if sq == guard1_squad:
        return cw_0.gone(guard1_squad, "guard1_squad", false, "")
    if sq == intruder1_squad:
        return cw_1.gone(intruder1_squad, "intruder1_squad", false, "")
    if sq == guard2_squad:
        return cw_2.gone(guard2_squad, "guard2_squad", false, "")
    if sq == guard7_squad:
        return cw_3.gone(guard7_squad, "guard7_squad", false, "")
    if sq == intruder2_squad:
        return cw_4.gone(intruder2_squad, "intruder2_squad", false, "")
    if sq == guard3_squad:
        return cw_5.gone(guard3_squad, "guard3_squad", false, "")
    if sq == guard4_squad:
        return cw_6.gone(guard4_squad, "guard4_squad", false, "")
    if sq == guard5_squad:
        return cw_7.gone(guard5_squad, "guard5_squad", false, "")
    if sq == guard6_squad:
        return cw_8.gone(guard6_squad, "guard6_squad", false, "")
    if sq == taken_ultra_squad:
        return cw_9.gone(taken_ultra_squad, "taken_ultra_squad", true, "a boss")
    if sq == wave1_fallen1_squad:
        return cw_10.gone(wave1_fallen1_squad, "wave1_fallen1_squad", false, "")
    if sq == wave1_fallen2_squad:
        return cw_11.gone(wave1_fallen2_squad, "wave1_fallen2_squad", false, "")
    if sq == wave1_fallen3_squad:
        return cw_12.gone(wave1_fallen3_squad, "wave1_fallen3_squad", false, "")
    if sq == wave1_fallen4_squad:
        return cw_13.gone(wave1_fallen4_squad, "wave1_fallen4_squad", false, "")
    if sq == wave1_fallen5_squad:
        return cw_14.gone(wave1_fallen5_squad, "wave1_fallen5_squad", false, "")
    if sq == wave1_fallen6_squad:
        return cw_15.gone(wave1_fallen6_squad, "wave1_fallen6_squad", false, "")
    if sq == wave2_cabal1_squad:
        return cw_16.gone(wave2_cabal1_squad, "wave2_cabal1_squad", false, "")
    if sq == wave2_cabal3_squad:
        return cw_17.gone(wave2_cabal3_squad, "wave2_cabal3_squad", false, "")
    if sq == wave2_cabal4_squad:
        return cw_18.gone(wave2_cabal4_squad, "wave2_cabal4_squad", false, "")
    if sq == wave2_cabal2_squad:
        return cw_19.gone(wave2_cabal2_squad, "wave2_cabal2_squad", false, "")
    if sq == wave2_cabal5_squad:
        return cw_20.gone(wave2_cabal5_squad, "wave2_cabal5_squad", false, "")
    if sq == wave2_cabal6_squad:
        return cw_21.gone(wave2_cabal6_squad, "wave2_cabal6_squad", false, "")
    if sq == wave3_hive1_squad:
        return cw_22.gone(wave3_hive1_squad, "wave3_hive1_squad", false, "")
    if sq == wave3_hive1_summon_squad:
        return cw_23.gone(wave3_hive1_summon_squad, "wave3_hive1_summon_squad", false, "")
    if sq == wave3_hive2_squad:
        return cw_24.gone(wave3_hive2_squad, "wave3_hive2_squad", true, "in the last fight of this world, before its end")
    if sq == wave3_hive3_squad:
        return cw_25.gone(wave3_hive3_squad, "wave3_hive3_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(guard1_squad, "guard1_squad", false, "") or held
        held = cw_1.observe(intruder1_squad, "intruder1_squad", false, "") or held
        held = cw_2.observe(guard2_squad, "guard2_squad", false, "") or held
        held = cw_3.observe(guard7_squad, "guard7_squad", false, "") or held
        held = cw_4.observe(intruder2_squad, "intruder2_squad", false, "") or held
        held = cw_5.observe(guard3_squad, "guard3_squad", false, "") or held
        held = cw_6.observe(guard4_squad, "guard4_squad", false, "") or held
        held = cw_7.observe(guard5_squad, "guard5_squad", false, "") or held
        held = cw_8.observe(guard6_squad, "guard6_squad", false, "") or held
        held = cw_9.observe(taken_ultra_squad, "taken_ultra_squad", true, "a boss") or held
        held = cw_10.observe(wave1_fallen1_squad, "wave1_fallen1_squad", false, "") or held
        held = cw_11.observe(wave1_fallen2_squad, "wave1_fallen2_squad", false, "") or held
        held = cw_12.observe(wave1_fallen3_squad, "wave1_fallen3_squad", false, "") or held
        held = cw_13.observe(wave1_fallen4_squad, "wave1_fallen4_squad", false, "") or held
        held = cw_14.observe(wave1_fallen5_squad, "wave1_fallen5_squad", false, "") or held
        held = cw_15.observe(wave1_fallen6_squad, "wave1_fallen6_squad", false, "") or held
        held = cw_16.observe(wave2_cabal1_squad, "wave2_cabal1_squad", false, "") or held
        held = cw_17.observe(wave2_cabal3_squad, "wave2_cabal3_squad", false, "") or held
        held = cw_18.observe(wave2_cabal4_squad, "wave2_cabal4_squad", false, "") or held
        held = cw_19.observe(wave2_cabal2_squad, "wave2_cabal2_squad", false, "") or held
        held = cw_20.observe(wave2_cabal5_squad, "wave2_cabal5_squad", false, "") or held
        held = cw_21.observe(wave2_cabal6_squad, "wave2_cabal6_squad", false, "") or held
        held = cw_22.observe(wave3_hive1_squad, "wave3_hive1_squad", false, "") or held
        held = cw_23.observe(wave3_hive1_summon_squad, "wave3_hive1_summon_squad", false, "") or held
        held = cw_24.observe(wave3_hive2_squad, "wave3_hive2_squad", true, "in the last fight of this world, before its end") or held
        held = cw_25.observe(wave3_hive3_squad, "wave3_hive3_squad", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_toaster: no squad report from the game yet in this world: waits hold")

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

def begin_defence():
    sc_defence.wake()

# The squads in the eleven steps one run of the live capture shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_defence():
    place_squads([guard1_squad, intruder1_squad], [])
    sleep_until(squads_dead([guard1_squad, intruder1_squad], []))
    place_squads([guard2_squad, guard7_squad, intruder2_squad], [])
    sleep_until(squads_dead([guard2_squad, guard7_squad, intruder2_squad], []))
    place_squads([guard3_squad, guard4_squad], [])
    sleep_until(squads_dead([guard3_squad, guard4_squad], []))
    place_squads([guard5_squad, guard6_squad], [])
    sleep_until(squads_dead([guard5_squad, guard6_squad], []))
    place_squads([taken_ultra_squad], [])
    sleep_until(squads_dead([taken_ultra_squad], []))
    place_squads([wave1_fallen1_squad, wave1_fallen2_squad, wave1_fallen3_squad], [])
    sleep_until(squads_dead([wave1_fallen1_squad, wave1_fallen2_squad, wave1_fallen3_squad], []))
    place_squads([wave1_fallen4_squad, wave1_fallen5_squad, wave1_fallen6_squad], [])
    sleep_until(squads_dead([wave1_fallen4_squad, wave1_fallen5_squad, wave1_fallen6_squad], []))
    place_squads([wave2_cabal1_squad, wave2_cabal3_squad, wave2_cabal4_squad], [])
    sleep_until(squads_dead([wave2_cabal1_squad, wave2_cabal3_squad, wave2_cabal4_squad], []))
    place_squads([wave2_cabal2_squad, wave2_cabal5_squad, wave2_cabal6_squad, wave3_hive1_squad, wave3_hive1_summon_squad], [])
    sleep_until(squads_dead([wave2_cabal2_squad, wave2_cabal5_squad, wave2_cabal6_squad, wave3_hive1_squad, wave3_hive1_summon_squad], []))
    place_squads([wave3_hive2_squad], [])
    sleep_until(squads_dead([wave3_hive2_squad], []))
    place_squads([wave3_hive3_squad], [])
    sleep_until(squads_dead([wave3_hive3_squad], []))
    defence_done = true

def defence_cleared():
    return defence_done
