# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_beagle\mission_beagle\bundle_9cf102d4.es
#
# The rocketyard: the bundle 0x9cf102d4 (slice set 112; no name found for it). Written: its 19
# squads (two initial Hive squads and two Hive squads; the Fallen Vandal squad, the three Fallen
# squads, the Vandal reinforcement squad, the five Fallen reinforcement squads and the five ambush
# Vandal squads) and its welder-area trigger (pt_welderarea, with volume), declared and not waited
# on. Which of them the Hive objective and which the hostiles objective counts is inferred from
# the names (ours). Not written: the laser wall and blocker, the Hive attack object, the two
# objectives: nothing says what places them.

@activity_bundle(0x9cf102d4)
bool hive_done = false
bool hostiles_done = false
trigger_volume tv_welderarea
player_trigger pt_welderarea bind(tv_welderarea)
static_array<squad, 2> sq_initial_hive
static_array<squad, 2> sq_hive
squad sq_fallen_vandals_1
static_array<squad, 3> sq_fallen
squad sq_fallen_vandals_reinforce_1
static_array<squad, 5> sq_fallen_reinforce
squad sq_fallen_ambush_vandal_1
squad sq_fallen_ambush_vandal_2
squad sq_fallen_ambush_vandal_3
squad sq_fallen_ambush_vandal_4
squad sq_fallen_ambush_vandal_5
mission_beagle_squadwait cw_0
mission_beagle_squadwait cw_1
mission_beagle_squadwait cw_2
mission_beagle_squadwait cw_3
mission_beagle_squadwait cw_4
mission_beagle_squadwait cw_5
mission_beagle_squadwait cw_6
mission_beagle_squadwait cw_7
mission_beagle_squadwait cw_8
mission_beagle_squadwait cw_9
mission_beagle_squadwait cw_10
mission_beagle_squadwait cw_11
mission_beagle_squadwait cw_12
mission_beagle_squadwait cw_13
mission_beagle_squadwait cw_14
mission_beagle_squadwait cw_15
mission_beagle_squadwait cw_16
mission_beagle_squadwait cw_17
mission_beagle_squadwait cw_18

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_beagle_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_initial_hive[0]:
        cw_0.mark()
    if sq == sq_initial_hive[1]:
        cw_1.mark()
    if sq == sq_hive[0]:
        cw_2.mark()
    if sq == sq_hive[1]:
        cw_3.mark()
    if sq == sq_fallen_vandals_1:
        cw_4.mark()
    if sq == sq_fallen[0]:
        cw_5.mark()
    if sq == sq_fallen[1]:
        cw_6.mark()
    if sq == sq_fallen[2]:
        cw_7.mark()
    if sq == sq_fallen_vandals_reinforce_1:
        cw_8.mark()
    if sq == sq_fallen_reinforce[0]:
        cw_9.mark()
    if sq == sq_fallen_reinforce[1]:
        cw_10.mark()
    if sq == sq_fallen_reinforce[2]:
        cw_11.mark()
    if sq == sq_fallen_reinforce[3]:
        cw_12.mark()
    if sq == sq_fallen_reinforce[4]:
        cw_13.mark()
    if sq == sq_fallen_ambush_vandal_1:
        cw_14.mark()
    if sq == sq_fallen_ambush_vandal_2:
        cw_15.mark()
    if sq == sq_fallen_ambush_vandal_3:
        cw_16.mark()
    if sq == sq_fallen_ambush_vandal_4:
        cw_17.mark()
    if sq == sq_fallen_ambush_vandal_5:
        cw_18.mark()
    pass

def squad_gone(sq):
    if sq == sq_initial_hive[0]:
        return cw_0.gone(sq_initial_hive[0], "sq_initial_hive[0]", false, "")
    if sq == sq_initial_hive[1]:
        return cw_1.gone(sq_initial_hive[1], "sq_initial_hive[1]", false, "")
    if sq == sq_hive[0]:
        return cw_2.gone(sq_hive[0], "sq_hive[0]", false, "")
    if sq == sq_hive[1]:
        return cw_3.gone(sq_hive[1], "sq_hive[1]", false, "")
    if sq == sq_fallen_vandals_1:
        return cw_4.gone(sq_fallen_vandals_1, "sq_fallen_vandals_1", false, "")
    if sq == sq_fallen[0]:
        return cw_5.gone(sq_fallen[0], "sq_fallen[0]", false, "")
    if sq == sq_fallen[1]:
        return cw_6.gone(sq_fallen[1], "sq_fallen[1]", false, "")
    if sq == sq_fallen[2]:
        return cw_7.gone(sq_fallen[2], "sq_fallen[2]", false, "")
    if sq == sq_fallen_vandals_reinforce_1:
        return cw_8.gone(sq_fallen_vandals_reinforce_1, "sq_fallen_vandals_reinforce_1", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_reinforce[0]:
        return cw_9.gone(sq_fallen_reinforce[0], "sq_fallen_reinforce[0]", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_reinforce[1]:
        return cw_10.gone(sq_fallen_reinforce[1], "sq_fallen_reinforce[1]", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_reinforce[2]:
        return cw_11.gone(sq_fallen_reinforce[2], "sq_fallen_reinforce[2]", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_reinforce[3]:
        return cw_12.gone(sq_fallen_reinforce[3], "sq_fallen_reinforce[3]", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_reinforce[4]:
        return cw_13.gone(sq_fallen_reinforce[4], "sq_fallen_reinforce[4]", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_ambush_vandal_1:
        return cw_14.gone(sq_fallen_ambush_vandal_1, "sq_fallen_ambush_vandal_1", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_ambush_vandal_2:
        return cw_15.gone(sq_fallen_ambush_vandal_2, "sq_fallen_ambush_vandal_2", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_ambush_vandal_3:
        return cw_16.gone(sq_fallen_ambush_vandal_3, "sq_fallen_ambush_vandal_3", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_ambush_vandal_4:
        return cw_17.gone(sq_fallen_ambush_vandal_4, "sq_fallen_ambush_vandal_4", true, "in the last fight of this world, before its end")
    if sq == sq_fallen_ambush_vandal_5:
        return cw_18.gone(sq_fallen_ambush_vandal_5, "sq_fallen_ambush_vandal_5", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_initial_hive[0], "sq_initial_hive[0]", false, "") or held
        held = cw_1.observe(sq_initial_hive[1], "sq_initial_hive[1]", false, "") or held
        held = cw_2.observe(sq_hive[0], "sq_hive[0]", false, "") or held
        held = cw_3.observe(sq_hive[1], "sq_hive[1]", false, "") or held
        held = cw_4.observe(sq_fallen_vandals_1, "sq_fallen_vandals_1", false, "") or held
        held = cw_5.observe(sq_fallen[0], "sq_fallen[0]", false, "") or held
        held = cw_6.observe(sq_fallen[1], "sq_fallen[1]", false, "") or held
        held = cw_7.observe(sq_fallen[2], "sq_fallen[2]", false, "") or held
        held = cw_8.observe(sq_fallen_vandals_reinforce_1, "sq_fallen_vandals_reinforce_1", true, "in the last fight of this world, before its end") or held
        held = cw_9.observe(sq_fallen_reinforce[0], "sq_fallen_reinforce[0]", true, "in the last fight of this world, before its end") or held
        held = cw_10.observe(sq_fallen_reinforce[1], "sq_fallen_reinforce[1]", true, "in the last fight of this world, before its end") or held
        held = cw_11.observe(sq_fallen_reinforce[2], "sq_fallen_reinforce[2]", true, "in the last fight of this world, before its end") or held
        held = cw_12.observe(sq_fallen_reinforce[3], "sq_fallen_reinforce[3]", true, "in the last fight of this world, before its end") or held
        held = cw_13.observe(sq_fallen_reinforce[4], "sq_fallen_reinforce[4]", true, "in the last fight of this world, before its end") or held
        held = cw_14.observe(sq_fallen_ambush_vandal_1, "sq_fallen_ambush_vandal_1", true, "in the last fight of this world, before its end") or held
        held = cw_15.observe(sq_fallen_ambush_vandal_2, "sq_fallen_ambush_vandal_2", true, "in the last fight of this world, before its end") or held
        held = cw_16.observe(sq_fallen_ambush_vandal_3, "sq_fallen_ambush_vandal_3", true, "in the last fight of this world, before its end") or held
        held = cw_17.observe(sq_fallen_ambush_vandal_4, "sq_fallen_ambush_vandal_4", true, "in the last fight of this world, before its end") or held
        held = cw_18.observe(sq_fallen_ambush_vandal_5, "sq_fallen_ambush_vandal_5", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_beagle: no squad report from the game yet in this world: waits hold")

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

def begin_hive():
    sc_hive.wake()

script sc_hive():
    place_squads([], [sq_initial_hive])
    sleep_until(squads_dead([], [sq_initial_hive]))
    place_squads([], [sq_hive])
    sleep_until(squads_dead([], [sq_hive]))
    hive_done = true

def hive_cleared():
    return hive_done

def begin_hostiles():
    sc_hostiles.wake()

script sc_hostiles():
    place_squads([sq_fallen_vandals_1], [sq_fallen])
    sleep_until(squads_dead([sq_fallen_vandals_1], [sq_fallen]))
    place_squads([sq_fallen_vandals_reinforce_1], [sq_fallen_reinforce])
    sleep_until(squads_dead([sq_fallen_vandals_reinforce_1], [sq_fallen_reinforce]))
    place_squads([sq_fallen_ambush_vandal_1, sq_fallen_ambush_vandal_2, sq_fallen_ambush_vandal_3, sq_fallen_ambush_vandal_4, sq_fallen_ambush_vandal_5], [])
    sleep_until(squads_dead([sq_fallen_ambush_vandal_1, sq_fallen_ambush_vandal_2, sq_fallen_ambush_vandal_3, sq_fallen_ambush_vandal_4, sq_fallen_ambush_vandal_5], []))
    hostiles_done = true

def hostiles_cleared():
    return hostiles_done
