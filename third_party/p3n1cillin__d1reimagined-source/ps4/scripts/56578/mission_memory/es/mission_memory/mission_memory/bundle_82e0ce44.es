# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_memory\mission_memory\bundle_82e0ce44.es
#
# The hangar: the bundle 0x82e0ce44 (slice set 80; no name found for it). Written: the five squads
# (the locker room, the overwatch, the computer room, the transition and the scan), placed in the
# order of their names (ours). Not written: the main objective, the squad members, the firing
# areas and influencer sets: nothing says what places them.

@activity_bundle(0x82e0ce44)
bool hangar_done = false
squad sq_locker_room
squad sq_overwatch
squad sq_computer_room
squad sq_transition
squad sq_scan
objective main_objective
mission_memory_squadwait cw_0
mission_memory_squadwait cw_1
mission_memory_squadwait cw_2
mission_memory_squadwait cw_3
mission_memory_squadwait cw_4

def arm_squad(sq):
    sq.set_objective(main_objective)

# The wait on a squad (ours, see mission_memory_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_locker_room:
        cw_0.mark()
    if sq == sq_overwatch:
        cw_1.mark()
    if sq == sq_computer_room:
        cw_2.mark()
    if sq == sq_transition:
        cw_3.mark()
    if sq == sq_scan:
        cw_4.mark()
    pass

def squad_gone(sq):
    if sq == sq_locker_room:
        return cw_0.gone(sq_locker_room, "sq_locker_room", false, "")
    if sq == sq_overwatch:
        return cw_1.gone(sq_overwatch, "sq_overwatch", false, "")
    if sq == sq_computer_room:
        return cw_2.gone(sq_computer_room, "sq_computer_room", false, "")
    if sq == sq_transition:
        return cw_3.gone(sq_transition, "sq_transition", false, "")
    if sq == sq_scan:
        return cw_4.gone(sq_scan, "sq_scan", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_locker_room, "sq_locker_room", false, "") or held
        held = cw_1.observe(sq_overwatch, "sq_overwatch", false, "") or held
        held = cw_2.observe(sq_computer_room, "sq_computer_room", false, "") or held
        held = cw_3.observe(sq_transition, "sq_transition", false, "") or held
        held = cw_4.observe(sq_scan, "sq_scan", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_memory: no squad report from the game yet in this world: waits hold")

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

def begin_hangar():
    sc_hangar.wake()

script sc_hangar():
    place_squads([sq_locker_room], [])
    sleep_until(squads_dead([sq_locker_room], []))
    place_squads([sq_overwatch], [])
    sleep_until(squads_dead([sq_overwatch], []))
    place_squads([sq_computer_room], [])
    sleep_until(squads_dead([sq_computer_room], []))
    place_squads([sq_transition], [])
    sleep_until(squads_dead([sq_transition], []))
    place_squads([sq_scan], [])
    sleep_until(squads_dead([sq_scan], []))
    hangar_done = true

def hangar_cleared():
    return hangar_done
