# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_toaster\mission_toaster\bundle_438dbb7b.es
#
# The hold: the bundle 0x438dbb7b (slice set 96; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 96, in four steps in that
# order (the first guard and the first Hive minions and anchor; the second guard; the two officers
# and the third guard; the other Hive minions and anchor). Not written: the third anchor, the
# assassinate objective, the monitors of the bundle, the hold trigger, the assassinate kickoff,
# shortcut and shift triggers: one run of the live capture does not show them change and what
# places them is not in the rows.

@activity_bundle(0x438dbb7b)
bool hold_done = false
squad guard01_squad
squad minion_hive01_squad
squad minion_hive02_squad
squad minion_hive03_squad
squad anchor_hive01_squad
objective assassinate_objective
squad guard02_squad
squad officer01_squad
squad officer02_squad
squad guard03_squad
squad minion_hive04_squad
squad minion_hive05_squad
squad minion_hive06_squad
squad anchor_hive02_squad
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

def arm_squad(sq):
    sq.set_objective(assassinate_objective)

# The wait on a squad (ours, see mission_toaster_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == guard01_squad:
        cw_0.mark()
    if sq == minion_hive01_squad:
        cw_1.mark()
    if sq == minion_hive02_squad:
        cw_2.mark()
    if sq == minion_hive03_squad:
        cw_3.mark()
    if sq == anchor_hive01_squad:
        cw_4.mark()
    if sq == guard02_squad:
        cw_5.mark()
    if sq == officer01_squad:
        cw_6.mark()
    if sq == officer02_squad:
        cw_7.mark()
    if sq == guard03_squad:
        cw_8.mark()
    if sq == minion_hive04_squad:
        cw_9.mark()
    if sq == minion_hive05_squad:
        cw_10.mark()
    if sq == minion_hive06_squad:
        cw_11.mark()
    if sq == anchor_hive02_squad:
        cw_12.mark()
    pass

def squad_gone(sq):
    if sq == guard01_squad:
        return cw_0.gone(guard01_squad, "guard01_squad", false, "")
    if sq == minion_hive01_squad:
        return cw_1.gone(minion_hive01_squad, "minion_hive01_squad", false, "")
    if sq == minion_hive02_squad:
        return cw_2.gone(minion_hive02_squad, "minion_hive02_squad", false, "")
    if sq == minion_hive03_squad:
        return cw_3.gone(minion_hive03_squad, "minion_hive03_squad", false, "")
    if sq == anchor_hive01_squad:
        return cw_4.gone(anchor_hive01_squad, "anchor_hive01_squad", false, "")
    if sq == guard02_squad:
        return cw_5.gone(guard02_squad, "guard02_squad", false, "")
    if sq == officer01_squad:
        return cw_6.gone(officer01_squad, "officer01_squad", false, "")
    if sq == officer02_squad:
        return cw_7.gone(officer02_squad, "officer02_squad", false, "")
    if sq == guard03_squad:
        return cw_8.gone(guard03_squad, "guard03_squad", false, "")
    if sq == minion_hive04_squad:
        return cw_9.gone(minion_hive04_squad, "minion_hive04_squad", false, "")
    if sq == minion_hive05_squad:
        return cw_10.gone(minion_hive05_squad, "minion_hive05_squad", false, "")
    if sq == minion_hive06_squad:
        return cw_11.gone(minion_hive06_squad, "minion_hive06_squad", false, "")
    if sq == anchor_hive02_squad:
        return cw_12.gone(anchor_hive02_squad, "anchor_hive02_squad", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(guard01_squad, "guard01_squad", false, "") or held
        held = cw_1.observe(minion_hive01_squad, "minion_hive01_squad", false, "") or held
        held = cw_2.observe(minion_hive02_squad, "minion_hive02_squad", false, "") or held
        held = cw_3.observe(minion_hive03_squad, "minion_hive03_squad", false, "") or held
        held = cw_4.observe(anchor_hive01_squad, "anchor_hive01_squad", false, "") or held
        held = cw_5.observe(guard02_squad, "guard02_squad", false, "") or held
        held = cw_6.observe(officer01_squad, "officer01_squad", false, "") or held
        held = cw_7.observe(officer02_squad, "officer02_squad", false, "") or held
        held = cw_8.observe(guard03_squad, "guard03_squad", false, "") or held
        held = cw_9.observe(minion_hive04_squad, "minion_hive04_squad", false, "") or held
        held = cw_10.observe(minion_hive05_squad, "minion_hive05_squad", false, "") or held
        held = cw_11.observe(minion_hive06_squad, "minion_hive06_squad", false, "") or held
        held = cw_12.observe(anchor_hive02_squad, "anchor_hive02_squad", false, "") or held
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

def begin_hold():
    sc_hold.wake()

# The squads in the four steps one run of the live capture shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_hold():
    place_squads([guard01_squad, minion_hive01_squad, minion_hive02_squad, minion_hive03_squad, anchor_hive01_squad], [])
    sleep_until(squads_dead([guard01_squad, minion_hive01_squad, minion_hive02_squad, minion_hive03_squad, anchor_hive01_squad], []))
    place_squads([guard02_squad], [])
    sleep_until(squads_dead([guard02_squad], []))
    place_squads([officer01_squad, officer02_squad, guard03_squad], [])
    sleep_until(squads_dead([officer01_squad, officer02_squad, guard03_squad], []))
    place_squads([minion_hive04_squad, minion_hive05_squad, minion_hive06_squad, anchor_hive02_squad], [])
    sleep_until(squads_dead([minion_hive04_squad, minion_hive05_squad, minion_hive06_squad, anchor_hive02_squad], []))
    hold_done = true

def hold_cleared():
    return hold_done
