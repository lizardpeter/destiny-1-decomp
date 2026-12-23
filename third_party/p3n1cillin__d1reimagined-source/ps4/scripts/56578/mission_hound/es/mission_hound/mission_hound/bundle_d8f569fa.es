# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_hound\mission_hound\bundle_d8f569fa.es
#
# The bluff: the bundle 0xd8f569fa (slice set 8; no name found for it). Written: its five squads
# (two Vandal squads and three shank squads). Not written: the shield barrier, the enemy objective
# and the three triggers (their volumes carry other names).

@activity_bundle(0xd8f569fa)
bool bluff_done = false
squad hound_bluff_ext_vandal_2_squad
squad hound_bluff_ext_shank_1_squad
squad hound_bluff_ext_shank_3_squad
squad hound_bluff_ext_shank_3_squad_2
squad hound_bluff_ext_vandal_3_squad
objective hound_bluff_ext_enemy_obj
mission_hound_squadwait cw_0
mission_hound_squadwait cw_1
mission_hound_squadwait cw_2
mission_hound_squadwait cw_3
mission_hound_squadwait cw_4

def arm_squad(sq):
    sq.set_objective(hound_bluff_ext_enemy_obj)

# The wait on a squad (ours, see mission_hound_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == hound_bluff_ext_vandal_2_squad:
        cw_0.mark()
    if sq == hound_bluff_ext_shank_1_squad:
        cw_1.mark()
    if sq == hound_bluff_ext_shank_3_squad:
        cw_2.mark()
    if sq == hound_bluff_ext_shank_3_squad_2:
        cw_3.mark()
    if sq == hound_bluff_ext_vandal_3_squad:
        cw_4.mark()
    pass

def squad_gone(sq):
    if sq == hound_bluff_ext_vandal_2_squad:
        return cw_0.gone(hound_bluff_ext_vandal_2_squad, "hound_bluff_ext_vandal_2_squad", false, "")
    if sq == hound_bluff_ext_shank_1_squad:
        return cw_1.gone(hound_bluff_ext_shank_1_squad, "hound_bluff_ext_shank_1_squad", false, "")
    if sq == hound_bluff_ext_shank_3_squad:
        return cw_2.gone(hound_bluff_ext_shank_3_squad, "hound_bluff_ext_shank_3_squad", false, "")
    if sq == hound_bluff_ext_shank_3_squad_2:
        return cw_3.gone(hound_bluff_ext_shank_3_squad_2, "hound_bluff_ext_shank_3_squad_2", false, "")
    if sq == hound_bluff_ext_vandal_3_squad:
        return cw_4.gone(hound_bluff_ext_vandal_3_squad, "hound_bluff_ext_vandal_3_squad", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(hound_bluff_ext_vandal_2_squad, "hound_bluff_ext_vandal_2_squad", false, "") or held
        held = cw_1.observe(hound_bluff_ext_shank_1_squad, "hound_bluff_ext_shank_1_squad", false, "") or held
        held = cw_2.observe(hound_bluff_ext_shank_3_squad, "hound_bluff_ext_shank_3_squad", false, "") or held
        held = cw_3.observe(hound_bluff_ext_shank_3_squad_2, "hound_bluff_ext_shank_3_squad_2", false, "") or held
        held = cw_4.observe(hound_bluff_ext_vandal_3_squad, "hound_bluff_ext_vandal_3_squad", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_hound: no squad report from the game yet in this world: waits hold")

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

def begin_bluff():
    sc_bluff.wake()

script sc_bluff():
    place_squads([hound_bluff_ext_vandal_2_squad, hound_bluff_ext_shank_1_squad, hound_bluff_ext_shank_3_squad, hound_bluff_ext_shank_3_squad_2, hound_bluff_ext_vandal_3_squad], [])
    sleep_until(squads_dead([hound_bluff_ext_vandal_2_squad, hound_bluff_ext_shank_1_squad, hound_bluff_ext_shank_3_squad, hound_bluff_ext_shank_3_squad_2, hound_bluff_ext_vandal_3_squad], []))
    bluff_done = true

def bluff_cleared():
    return bluff_done
