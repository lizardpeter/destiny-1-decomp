# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_pact\mission_pact\bundle_61b048de.es
#
# The refinery: the bundle 0x61b048de (slice set 152; no name found for it). Written: the eight
# squads one run of the live capture shows change, in that order (sq_fallen_strike01,
# sq_hive_strike01 and 02, sq_hive_pod01, sq_hive_runners01, sq_fallen_pod01, sq_hive_guards01,
# sq_fallen_guards01), and the two spawn triggers it crosses (pt_hive_faction_spawn,
# pt_servitor_spawn), declared (what each gates is not observed). Not written: the Fallen strike
# 02, pod 02 and guards 02, the servitor, the Hive pod 02, the runner monitors, the Hive runners'
# volumes and the two objective rows: one run of the live capture does not show them change and
# what places them is not in the rows.

@activity_bundle(0x61b048de)
bool fight_done = false
trigger_volume tv_hive_faction_spawn
player_trigger pt_hive_faction_spawn bind(tv_hive_faction_spawn)
trigger_volume tv_servitor_spawn
player_trigger pt_servitor_spawn bind(tv_servitor_spawn)
squad sq_fallen_strike01
squad sq_hive_strike01
squad sq_hive_strike02
squad sq_hive_pod01
squad sq_hive_runners01
squad sq_fallen_pod01
squad sq_hive_guards01
squad sq_fallen_guards01
mission_pact_squadwait cw_0
mission_pact_squadwait cw_1
mission_pact_squadwait cw_2
mission_pact_squadwait cw_3
mission_pact_squadwait cw_4
mission_pact_squadwait cw_5
mission_pact_squadwait cw_6
mission_pact_squadwait cw_7

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_pact_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_fallen_strike01:
        cw_0.mark()
    if sq == sq_hive_strike01:
        cw_1.mark()
    if sq == sq_hive_strike02:
        cw_2.mark()
    if sq == sq_hive_pod01:
        cw_3.mark()
    if sq == sq_hive_runners01:
        cw_4.mark()
    if sq == sq_fallen_pod01:
        cw_5.mark()
    if sq == sq_hive_guards01:
        cw_6.mark()
    if sq == sq_fallen_guards01:
        cw_7.mark()
    pass

def squad_gone(sq):
    if sq == sq_fallen_strike01:
        return cw_0.gone(sq_fallen_strike01, "sq_fallen_strike01", false, "")
    if sq == sq_hive_strike01:
        return cw_1.gone(sq_hive_strike01, "sq_hive_strike01", false, "")
    if sq == sq_hive_strike02:
        return cw_2.gone(sq_hive_strike02, "sq_hive_strike02", false, "")
    if sq == sq_hive_pod01:
        return cw_3.gone(sq_hive_pod01, "sq_hive_pod01", false, "")
    if sq == sq_hive_runners01:
        return cw_4.gone(sq_hive_runners01, "sq_hive_runners01", false, "")
    if sq == sq_fallen_pod01:
        return cw_5.gone(sq_fallen_pod01, "sq_fallen_pod01", false, "")
    if sq == sq_hive_guards01:
        return cw_6.gone(sq_hive_guards01, "sq_hive_guards01", false, "")
    if sq == sq_fallen_guards01:
        return cw_7.gone(sq_fallen_guards01, "sq_fallen_guards01", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_fallen_strike01, "sq_fallen_strike01", false, "") or held
        held = cw_1.observe(sq_hive_strike01, "sq_hive_strike01", false, "") or held
        held = cw_2.observe(sq_hive_strike02, "sq_hive_strike02", false, "") or held
        held = cw_3.observe(sq_hive_pod01, "sq_hive_pod01", false, "") or held
        held = cw_4.observe(sq_hive_runners01, "sq_hive_runners01", false, "") or held
        held = cw_5.observe(sq_fallen_pod01, "sq_fallen_pod01", false, "") or held
        held = cw_6.observe(sq_hive_guards01, "sq_hive_guards01", false, "") or held
        held = cw_7.observe(sq_fallen_guards01, "sq_fallen_guards01", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_pact: no squad report from the game yet in this world: waits hold")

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

def begin_fight():
    sc_fight.wake()

# The squads in the order one run of the live capture shows them change; the placement is ours, the order is capture.
script sc_fight():
    place_squads([sq_fallen_strike01], [])
    place_squads([sq_hive_strike01], [])
    place_squads([sq_hive_strike02], [])
    place_squads([sq_hive_pod01], [])
    place_squads([sq_hive_runners01], [])
    place_squads([sq_fallen_pod01], [])
    place_squads([sq_hive_guards01], [])
    place_squads([sq_fallen_guards01], [])
    sleep_until(squads_dead([sq_fallen_strike01, sq_hive_strike01, sq_hive_strike02, sq_hive_pod01, sq_hive_runners01, sq_fallen_pod01, sq_hive_guards01, sq_fallen_guards01], []))
    fight_done = true

def fight_cleared():
    return fight_done

def party_arrived():
    return pt_hive_faction_spawn.is_triggered() or pt_servitor_spawn.is_triggered()
