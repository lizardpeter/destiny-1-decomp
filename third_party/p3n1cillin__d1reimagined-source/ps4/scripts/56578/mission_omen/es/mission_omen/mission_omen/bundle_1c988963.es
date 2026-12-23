# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_omen\mission_omen\bundle_1c988963.es
#
# The hold: the bundle 0x1c988963 (slice set 96; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 96, in that order: the front
# room's floor fodder and phalanx, the mid room's catwalk legionary and under-catwalk fodder, the
# final room's lure psions, the terminal phalanx and core and the terminal psions. Not written:
# the front room's psions and nook fodder, the mid room's catwalk anchor, the second-tier squads
# (_t2), the terminal object and its ghost link, the four room triggers and the objective row: one
# run of the live capture does not show them change and what places them is not in the rows.

@activity_bundle(0x1c988963)
bool hold_done = false
squad _sq_front_room_floor_fodder
objective _obj_cabal
squad _sq_front_room_phalanx
squad _sq_mid_room_catwalk_legionary
squad _sq_mid_room_under_catwalk_fodder
squad _sq_final_room_lure_psions
squad _sq_final_room_terminal_phalanx
squad _sq_final_room_terminal_core
squad _sq_final_room_terminal_psions
mission_omen_squadwait cw_0
mission_omen_squadwait cw_1
mission_omen_squadwait cw_2
mission_omen_squadwait cw_3
mission_omen_squadwait cw_4
mission_omen_squadwait cw_5
mission_omen_squadwait cw_6
mission_omen_squadwait cw_7

def arm_squad(sq):
    sq.set_objective(_obj_cabal)

# The wait on a squad (ours, see mission_omen_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == _sq_front_room_floor_fodder:
        cw_0.mark()
    if sq == _sq_front_room_phalanx:
        cw_1.mark()
    if sq == _sq_mid_room_catwalk_legionary:
        cw_2.mark()
    if sq == _sq_mid_room_under_catwalk_fodder:
        cw_3.mark()
    if sq == _sq_final_room_lure_psions:
        cw_4.mark()
    if sq == _sq_final_room_terminal_phalanx:
        cw_5.mark()
    if sq == _sq_final_room_terminal_core:
        cw_6.mark()
    if sq == _sq_final_room_terminal_psions:
        cw_7.mark()
    pass

def squad_gone(sq):
    if sq == _sq_front_room_floor_fodder:
        return cw_0.gone(_sq_front_room_floor_fodder, "_sq_front_room_floor_fodder", false, "")
    if sq == _sq_front_room_phalanx:
        return cw_1.gone(_sq_front_room_phalanx, "_sq_front_room_phalanx", false, "")
    if sq == _sq_mid_room_catwalk_legionary:
        return cw_2.gone(_sq_mid_room_catwalk_legionary, "_sq_mid_room_catwalk_legionary", false, "")
    if sq == _sq_mid_room_under_catwalk_fodder:
        return cw_3.gone(_sq_mid_room_under_catwalk_fodder, "_sq_mid_room_under_catwalk_fodder", false, "")
    if sq == _sq_final_room_lure_psions:
        return cw_4.gone(_sq_final_room_lure_psions, "_sq_final_room_lure_psions", false, "")
    if sq == _sq_final_room_terminal_phalanx:
        return cw_5.gone(_sq_final_room_terminal_phalanx, "_sq_final_room_terminal_phalanx", false, "")
    if sq == _sq_final_room_terminal_core:
        return cw_6.gone(_sq_final_room_terminal_core, "_sq_final_room_terminal_core", false, "")
    if sq == _sq_final_room_terminal_psions:
        return cw_7.gone(_sq_final_room_terminal_psions, "_sq_final_room_terminal_psions", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(_sq_front_room_floor_fodder, "_sq_front_room_floor_fodder", false, "") or held
        held = cw_1.observe(_sq_front_room_phalanx, "_sq_front_room_phalanx", false, "") or held
        held = cw_2.observe(_sq_mid_room_catwalk_legionary, "_sq_mid_room_catwalk_legionary", false, "") or held
        held = cw_3.observe(_sq_mid_room_under_catwalk_fodder, "_sq_mid_room_under_catwalk_fodder", false, "") or held
        held = cw_4.observe(_sq_final_room_lure_psions, "_sq_final_room_lure_psions", false, "") or held
        held = cw_5.observe(_sq_final_room_terminal_phalanx, "_sq_final_room_terminal_phalanx", false, "") or held
        held = cw_6.observe(_sq_final_room_terminal_core, "_sq_final_room_terminal_core", false, "") or held
        held = cw_7.observe(_sq_final_room_terminal_psions, "_sq_final_room_terminal_psions", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_omen: no squad report from the game yet in this world: waits hold")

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
    place_squads([_sq_front_room_floor_fodder], [])
    place_squads([_sq_front_room_phalanx], [])
    place_squads([_sq_mid_room_catwalk_legionary], [])
    place_squads([_sq_mid_room_under_catwalk_fodder], [])
    place_squads([_sq_final_room_lure_psions], [])
    place_squads([_sq_final_room_terminal_phalanx], [])
    place_squads([_sq_final_room_terminal_core], [])
    place_squads([_sq_final_room_terminal_psions], [])
    sleep_until(squads_dead([_sq_front_room_floor_fodder, _sq_front_room_phalanx, _sq_mid_room_catwalk_legionary, _sq_mid_room_under_catwalk_fodder, _sq_final_room_lure_psions, _sq_final_room_terminal_phalanx, _sq_final_room_terminal_core, _sq_final_room_terminal_psions], []))
    hold_done = true

def fight_cleared():
    return hold_done
