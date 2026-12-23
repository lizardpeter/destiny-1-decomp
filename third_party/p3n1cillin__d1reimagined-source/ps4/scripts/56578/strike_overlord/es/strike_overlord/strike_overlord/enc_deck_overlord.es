# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_overlord\strike_overlord\enc_deck_overlord.es
#
# The deck: the encounter of deck_goto, in the bundle whose group id is 0xce021118 (slice set
# 88, region deck; its name was not found, so the file name is ours). The performance squads,
# the guards, the fodder and the rush at the lockdown volume (pt_lockdown). The Taken variants
# (names ending in _taken) and the Taken turrets are not placed. Authored from the row names
# (the bundle's objectives are obj_deck_performance and obj_deck_battle, in this order); the
# order of the squads is ours. Not written: the retreat and hull volumes (pt_retreat01,
# pt_retreat02, pt_enter_hull, pt_enter_crux), the mines, the dynamic objects, the racial loot
# and the ammo crates.

@activity_bundle(0xCE021118)
bool deck_done = false
squad sq_performance01
squad sq_performance02
squad sq_performance03
squad sq_anchor
squad sq_named_centurion
squad sq_guard01
squad sq_guard02
squad sq_fodder01
squad sq_fodder02
squad sq_rabbit
squad sq_rush
squad sq_named_wizard
trigger_volume tv_lockdown
player_trigger pt_lockdown bind(tv_lockdown)
strike_overlord_squadwait cw_0
strike_overlord_squadwait cw_1
strike_overlord_squadwait cw_2
strike_overlord_squadwait cw_3
strike_overlord_squadwait cw_4
strike_overlord_squadwait cw_5
strike_overlord_squadwait cw_6
strike_overlord_squadwait cw_7
strike_overlord_squadwait cw_8
strike_overlord_squadwait cw_9
strike_overlord_squadwait cw_10
strike_overlord_squadwait cw_11

# The wait on a squad (ours, see strike_overlord_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_performance01:
        cw_0.mark()
    if sq == sq_performance02:
        cw_1.mark()
    if sq == sq_performance03:
        cw_2.mark()
    if sq == sq_anchor:
        cw_3.mark()
    if sq == sq_named_centurion:
        cw_4.mark()
    if sq == sq_guard01:
        cw_5.mark()
    if sq == sq_guard02:
        cw_6.mark()
    if sq == sq_fodder01:
        cw_7.mark()
    if sq == sq_fodder02:
        cw_8.mark()
    if sq == sq_rabbit:
        cw_9.mark()
    if sq == sq_named_wizard:
        cw_10.mark()
    if sq == sq_rush:
        cw_11.mark()
    pass

def squad_gone(sq):
    if sq == sq_performance01:
        return cw_0.gone(sq_performance01, "sq_performance01", false, "")
    if sq == sq_performance02:
        return cw_1.gone(sq_performance02, "sq_performance02", false, "")
    if sq == sq_performance03:
        return cw_2.gone(sq_performance03, "sq_performance03", false, "")
    if sq == sq_anchor:
        return cw_3.gone(sq_anchor, "sq_anchor", false, "")
    if sq == sq_named_centurion:
        return cw_4.gone(sq_named_centurion, "sq_named_centurion", false, "")
    if sq == sq_guard01:
        return cw_5.gone(sq_guard01, "sq_guard01", false, "")
    if sq == sq_guard02:
        return cw_6.gone(sq_guard02, "sq_guard02", false, "")
    if sq == sq_fodder01:
        return cw_7.gone(sq_fodder01, "sq_fodder01", false, "")
    if sq == sq_fodder02:
        return cw_8.gone(sq_fodder02, "sq_fodder02", false, "")
    if sq == sq_rabbit:
        return cw_9.gone(sq_rabbit, "sq_rabbit", false, "")
    if sq == sq_named_wizard:
        return cw_10.gone(sq_named_wizard, "sq_named_wizard", false, "")
    if sq == sq_rush:
        return cw_11.gone(sq_rush, "sq_rush", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_performance01, "sq_performance01", false, "") or held
        held = cw_1.observe(sq_performance02, "sq_performance02", false, "") or held
        held = cw_2.observe(sq_performance03, "sq_performance03", false, "") or held
        held = cw_3.observe(sq_anchor, "sq_anchor", false, "") or held
        held = cw_4.observe(sq_named_centurion, "sq_named_centurion", false, "") or held
        held = cw_5.observe(sq_guard01, "sq_guard01", false, "") or held
        held = cw_6.observe(sq_guard02, "sq_guard02", false, "") or held
        held = cw_7.observe(sq_fodder01, "sq_fodder01", false, "") or held
        held = cw_8.observe(sq_fodder02, "sq_fodder02", false, "") or held
        held = cw_9.observe(sq_rabbit, "sq_rabbit", false, "") or held
        held = cw_10.observe(sq_named_wizard, "sq_named_wizard", false, "") or held
        held = cw_11.observe(sq_rush, "sq_rush", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_overlord: no squad report from the game yet in this world: waits hold")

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

def begin_deck():
    sc_deck.wake()

script sc_deck():
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_lockdown.reset()
    fight([sq_performance01, sq_performance02, sq_performance03])
    fight([sq_anchor, sq_named_centurion, sq_guard01, sq_guard02])
    fight([sq_fodder01, sq_fodder02, sq_rabbit, sq_named_wizard])
    sleep_until(pt_lockdown.is_triggered())
    fight([sq_rush])
    deck_done = true

def deck_cleared():
    return deck_done
