# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_kingpin\strike_kingpin\strike_kingpin_lowercitadel.es
#
# The lower citadel: the encounter of goto_lowercitadel, in the bundle
# strike_kingpin_lowercitadel (group id 0x6795a4ee, slice set 40, region lowercitadel). The
# Taken landing squad and the four Taken squads, at the volume the party enters by
# (pt_lc_enter). The bundle holds a Hive twin of the squads (sq_hive, sq_hive_landing) and a
# second objective for it (obj_hive_lowercitadel): only the Taken ones are placed, which of the
# two the strike plays is open. Authored from the row names; the order of the squads is ours.
# Not written: the two Fallen dropship prefabs (their pilots and objectives), the five blight
# prefabs, the Taken effect object and the kill volumes.

@activity_bundle("strike_kingpin_lowercitadel")
bool fight_done = false
static_array<squad, 4> sq_taken
squad sq_landing
trigger_volume tv_lc_enter
player_trigger pt_lc_enter bind(tv_lc_enter)
strike_kingpin_squadwait cw_0
strike_kingpin_squadwait cw_1
strike_kingpin_squadwait cw_2
strike_kingpin_squadwait cw_3
strike_kingpin_squadwait cw_4

# The wait on a squad (ours, see strike_kingpin_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_landing:
        cw_0.mark()
    if sq == sq_taken[0]:
        cw_1.mark()
    if sq == sq_taken[1]:
        cw_2.mark()
    if sq == sq_taken[2]:
        cw_3.mark()
    if sq == sq_taken[3]:
        cw_4.mark()
    pass

def squad_gone(sq):
    if sq == sq_landing:
        return cw_0.gone(sq_landing, "sq_landing", false, "")
    if sq == sq_taken[0]:
        return cw_1.gone(sq_taken[0], "sq_taken[0]", false, "")
    if sq == sq_taken[1]:
        return cw_2.gone(sq_taken[1], "sq_taken[1]", false, "")
    if sq == sq_taken[2]:
        return cw_3.gone(sq_taken[2], "sq_taken[2]", false, "")
    if sq == sq_taken[3]:
        return cw_4.gone(sq_taken[3], "sq_taken[3]", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_landing, "sq_landing", false, "") or held
        held = cw_1.observe(sq_taken[0], "sq_taken[0]", false, "") or held
        held = cw_2.observe(sq_taken[1], "sq_taken[1]", false, "") or held
        held = cw_3.observe(sq_taken[2], "sq_taken[2]", false, "") or held
        held = cw_4.observe(sq_taken[3], "sq_taken[3]", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_kingpin: no squad report from the game yet in this world: waits hold")

def place_group(squads):
    for sq in squads:
        carry_mark(sq)
        sq.place()

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

# Place a group and wait for it to be dead.
def fight(squads):
    place_group(squads)
    sleep_until(group_dead(squads))

def begin_fight():
    sc_fight.wake()

script sc_fight():
    pt_lc_enter.reset()
    sleep_until(pt_lc_enter.is_triggered())
    fight([sq_landing])
    fight([sq_taken[0], sq_taken[1]])
    fight([sq_taken[2], sq_taken[3]])
    fight_done = true

def fight_cleared():
    return fight_done
