# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_dolphin_dlc03\strike_dolphin_dlc03\enc_dolphin_array_dlc03.es
#
# The array: the encounter of phase03_trans, in the bundle enc_dolphin_array_dlc03 (slice set 0).
# Two Fallen overwatch squads, two Hive brawl squads and the Hive interior, spawned at the spawn
# volume (pt_spawn_enemies). Authored from the row names; the order is ours. Not written: the AI
# objective (obj_all).

@activity_bundle("enc_dolphin_array_dlc03")
bool array_done = false
trigger_volume tv_spawn_enemies
player_trigger pt_spawn_enemies bind(tv_spawn_enemies)
squad sq_fallen_overwatch
squad sq_fallen_overwatch_1
squad sq_hive_brawl
squad sq_hive_brawl_1
squad sq_hive_interior
objective obj_all
strike_dolphin_dlc03_squadwait cw_0
strike_dolphin_dlc03_squadwait cw_1
strike_dolphin_dlc03_squadwait cw_2
strike_dolphin_dlc03_squadwait cw_3
strike_dolphin_dlc03_squadwait cw_4

def arm_squad(sq):
    sq.set_objective(obj_all)

# The wait on a squad (ours, see strike_dolphin_dlc03_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_fallen_overwatch:
        cw_0.mark()
    if sq == sq_fallen_overwatch_1:
        cw_1.mark()
    if sq == sq_hive_brawl:
        cw_2.mark()
    if sq == sq_hive_brawl_1:
        cw_3.mark()
    if sq == sq_hive_interior:
        cw_4.mark()
    pass

def squad_gone(sq):
    if sq == sq_fallen_overwatch:
        return cw_0.gone(sq_fallen_overwatch, "sq_fallen_overwatch", false, "")
    if sq == sq_fallen_overwatch_1:
        return cw_1.gone(sq_fallen_overwatch_1, "sq_fallen_overwatch_1", false, "")
    if sq == sq_hive_brawl:
        return cw_2.gone(sq_hive_brawl, "sq_hive_brawl", false, "")
    if sq == sq_hive_brawl_1:
        return cw_3.gone(sq_hive_brawl_1, "sq_hive_brawl_1", false, "")
    if sq == sq_hive_interior:
        return cw_4.gone(sq_hive_interior, "sq_hive_interior", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_fallen_overwatch, "sq_fallen_overwatch", false, "") or held
        held = cw_1.observe(sq_fallen_overwatch_1, "sq_fallen_overwatch_1", false, "") or held
        held = cw_2.observe(sq_hive_brawl, "sq_hive_brawl", false, "") or held
        held = cw_3.observe(sq_hive_brawl_1, "sq_hive_brawl_1", false, "") or held
        held = cw_4.observe(sq_hive_interior, "sq_hive_interior", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_dolphin_dlc03: no squad report from the game yet in this world: waits hold")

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

def begin_array():
    sc_array.wake()

script sc_array():
    pt_spawn_enemies.reset()
    sleep_until(pt_spawn_enemies.is_triggered())
    fight([sq_fallen_overwatch, sq_fallen_overwatch_1, sq_hive_brawl, sq_hive_brawl_1, sq_hive_interior], [])
    array_done = true

def array_cleared():
    return array_done
