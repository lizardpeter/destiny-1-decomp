# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_elevator\mission_elevator\bundle_73410941.es
#
# The ship: the bundle 0x73410941 (slice set 168; no name found for it). Written: the squads one
# run of the live capture shows change, in that order: the right psion squad, then the left. Not
# written: the snipers, the anchors, the psion spawn trigger and volume, the hangar door and its
# device, the Taken fx object, the kill volumes, the firing areas and the squad group: one run of
# the live capture does not show them change and what places them is not in the rows.

@activity_bundle(0x73410941)
bool psions_done = false
squad psion_right_squad
squad psion_left_squad
objective mission_elevator_ship_objective
mission_elevator_squadwait cw_0
mission_elevator_squadwait cw_1

def arm_squad(sq):
    sq.set_objective(mission_elevator_ship_objective)

# The wait on a squad (ours, see mission_elevator_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == psion_right_squad:
        cw_0.mark()
    if sq == psion_left_squad:
        cw_1.mark()
    pass

def squad_gone(sq):
    if sq == psion_right_squad:
        return cw_0.gone(psion_right_squad, "psion_right_squad", false, "")
    if sq == psion_left_squad:
        return cw_1.gone(psion_left_squad, "psion_left_squad", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(psion_right_squad, "psion_right_squad", false, "") or held
        held = cw_1.observe(psion_left_squad, "psion_left_squad", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_elevator: no squad report from the game yet in this world: waits hold")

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

def begin_psions():
    sc_psions.wake()

script sc_psions():
    place_squads([psion_right_squad], [])
    place_squads([psion_left_squad], [])
    sleep_until(squads_dead([psion_right_squad, psion_left_squad], []))
    psions_done = true

def psions_cleared():
    return psions_done
