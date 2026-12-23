# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_bonzo_dlc01\quest_bonzo_dlc01\bundle_02136f70.es
#
# The grotto: the bundle 0x02136f70 (slice set 120; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 120, in that order: the knight
# boss; the hall thrall squad and the shooters; the lake thrall squad; the two boomer squads; and
# the two triggers with volumes it crosses (pt_intro and pt_grounded), declared and not waited on
# (what they gate is not observed). Not written: the teleport source and destination points, the
# wizard spawn object, the 28 cloud trap placements, the grounded hop-on and filter, the kill
# volumes and the objective: one run of the live capture does not show them change and what places
# them is not in the rows.

@activity_bundle(0x02136f70)
bool grotto_done = false
bool fight_done = false
trigger_volume tv_intro
player_trigger pt_intro bind(tv_intro)
trigger_volume tv_grounded
player_trigger pt_grounded bind(tv_grounded)
squad sq_knight_boss
squad sq_hall_thrall
squad sq_shooters
squad sq_lake_thrall
squad sq_boomer1
squad sq_boomer2
objective obj_bonzo
quest_bonzo_dlc01_squadwait cw_0

def arm_squad(sq):
    sq.set_objective(obj_bonzo)

# The wait on a squad (ours, see quest_bonzo_dlc01_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_knight_boss:
        cw_0.mark()
    pass

def squad_gone(sq):
    if sq == sq_knight_boss:
        return cw_0.gone(sq_knight_boss, "sq_knight_boss", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_knight_boss, "sq_knight_boss", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_bonzo_dlc01: no squad report from the game yet in this world: waits hold")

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

def begin_grotto():
    sc_grotto.wake()

script sc_grotto():
    place_squads([sq_knight_boss], [])
    place_squads([sq_hall_thrall, sq_shooters], [])
    place_squads([sq_lake_thrall], [])
    place_squads([sq_boomer1, sq_boomer2], [])
    grotto_done = true

def grotto_cleared():
    return grotto_done

def begin_fight():
    sc_fight.wake()

script sc_fight():
    sleep_until(squads_dead([sq_knight_boss], []))
    fight_done = true

def fight_cleared():
    return fight_done
