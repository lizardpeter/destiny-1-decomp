# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_kingpin\strike_kingpin\strike_kingpin_reactor.es
#
# The reactor: the encounter of outer_reactor and boss_reactor, in the bundle
# strike_kingpin_reactor (group id 0x41a5545b, slice set 72, region reactor). The outer beasts
# and rings at the bubble volume (pt_enter_bubble) and the trolls after them (the goop trigger
# pt_outer_goop has no volume row and is not used), the worshipers, the boss's skivers and the
# boss (sq_kingpin_boss, with its knight actor). Authored from the row names (the bundle's
# objectives are obj_reactor and the miasma prefab's obj_blights); which squads belong to the
# destroy-the-blight objective and which to the boss is ours. Not written: the miasma prefab
# (about a hundred rows: its squads, its blight floors, fences and status volumes), the initial
# and outer blight prefabs, the six capacitor monitors and volumes, the encounter starter, the
# ammo crates, the kill volumes and the Taken effect object.

@activity_bundle("strike_kingpin_reactor")
bool outer_done = false
bool blight_done = false
bool boss_done = false
squad sq_kingpin_boss
squad_member sq_kingpin_boss__knight
squad sq_boss_skivers
static_array<squad, 3> sq_outer_beast
static_array<squad, 3> sq_outer_ring
static_array<squad, 6> sq_outer_troll
squad sq_worshipers
trigger_volume tv_enter_bubble
player_trigger pt_enter_bubble bind(tv_enter_bubble)
strike_kingpin_squadwait cw_0
strike_kingpin_squadwait cw_1
strike_kingpin_squadwait cw_2
strike_kingpin_squadwait cw_3
strike_kingpin_squadwait cw_4
strike_kingpin_squadwait cw_5
strike_kingpin_squadwait cw_6
strike_kingpin_squadwait cw_7
strike_kingpin_squadwait cw_8
strike_kingpin_squadwait cw_9
strike_kingpin_squadwait cw_10
strike_kingpin_squadwait cw_11
strike_kingpin_squadwait cw_12
strike_kingpin_squadwait cw_13

# The wait on a squad (ours, see strike_kingpin_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_outer_beast[0]:
        cw_0.mark()
    if sq == sq_outer_beast[1]:
        cw_1.mark()
    if sq == sq_outer_beast[2]:
        cw_2.mark()
    if sq == sq_outer_ring[0]:
        cw_3.mark()
    if sq == sq_outer_ring[1]:
        cw_4.mark()
    if sq == sq_outer_ring[2]:
        cw_5.mark()
    if sq == sq_outer_troll[0]:
        cw_6.mark()
    if sq == sq_outer_troll[1]:
        cw_7.mark()
    if sq == sq_outer_troll[2]:
        cw_8.mark()
    if sq == sq_outer_troll[3]:
        cw_9.mark()
    if sq == sq_outer_troll[4]:
        cw_10.mark()
    if sq == sq_outer_troll[5]:
        cw_11.mark()
    if sq == sq_worshipers:
        cw_12.mark()
    if sq == sq_boss_skivers:
        cw_13.mark()
    pass

def squad_gone(sq):
    if sq == sq_outer_beast[0]:
        return cw_0.gone(sq_outer_beast[0], "sq_outer_beast[0]", false, "")
    if sq == sq_outer_beast[1]:
        return cw_1.gone(sq_outer_beast[1], "sq_outer_beast[1]", false, "")
    if sq == sq_outer_beast[2]:
        return cw_2.gone(sq_outer_beast[2], "sq_outer_beast[2]", false, "")
    if sq == sq_outer_ring[0]:
        return cw_3.gone(sq_outer_ring[0], "sq_outer_ring[0]", false, "")
    if sq == sq_outer_ring[1]:
        return cw_4.gone(sq_outer_ring[1], "sq_outer_ring[1]", false, "")
    if sq == sq_outer_ring[2]:
        return cw_5.gone(sq_outer_ring[2], "sq_outer_ring[2]", false, "")
    if sq == sq_outer_troll[0]:
        return cw_6.gone(sq_outer_troll[0], "sq_outer_troll[0]", false, "")
    if sq == sq_outer_troll[1]:
        return cw_7.gone(sq_outer_troll[1], "sq_outer_troll[1]", false, "")
    if sq == sq_outer_troll[2]:
        return cw_8.gone(sq_outer_troll[2], "sq_outer_troll[2]", false, "")
    if sq == sq_outer_troll[3]:
        return cw_9.gone(sq_outer_troll[3], "sq_outer_troll[3]", false, "")
    if sq == sq_outer_troll[4]:
        return cw_10.gone(sq_outer_troll[4], "sq_outer_troll[4]", false, "")
    if sq == sq_outer_troll[5]:
        return cw_11.gone(sq_outer_troll[5], "sq_outer_troll[5]", false, "")
    if sq == sq_worshipers:
        return cw_12.gone(sq_worshipers, "sq_worshipers", false, "")
    if sq == sq_boss_skivers:
        return cw_13.gone(sq_boss_skivers, "sq_boss_skivers", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_outer_beast[0], "sq_outer_beast[0]", false, "") or held
        held = cw_1.observe(sq_outer_beast[1], "sq_outer_beast[1]", false, "") or held
        held = cw_2.observe(sq_outer_beast[2], "sq_outer_beast[2]", false, "") or held
        held = cw_3.observe(sq_outer_ring[0], "sq_outer_ring[0]", false, "") or held
        held = cw_4.observe(sq_outer_ring[1], "sq_outer_ring[1]", false, "") or held
        held = cw_5.observe(sq_outer_ring[2], "sq_outer_ring[2]", false, "") or held
        held = cw_6.observe(sq_outer_troll[0], "sq_outer_troll[0]", false, "") or held
        held = cw_7.observe(sq_outer_troll[1], "sq_outer_troll[1]", false, "") or held
        held = cw_8.observe(sq_outer_troll[2], "sq_outer_troll[2]", false, "") or held
        held = cw_9.observe(sq_outer_troll[3], "sq_outer_troll[3]", false, "") or held
        held = cw_10.observe(sq_outer_troll[4], "sq_outer_troll[4]", false, "") or held
        held = cw_11.observe(sq_outer_troll[5], "sq_outer_troll[5]", false, "") or held
        held = cw_12.observe(sq_worshipers, "sq_worshipers", false, "") or held
        held = cw_13.observe(sq_boss_skivers, "sq_boss_skivers", true, "in the last fight of this world, before its end") or held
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

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

def begin_outer():
    sc_outer.wake()

script sc_outer():
    pt_enter_bubble.reset()
    sleep_until(pt_enter_bubble.is_triggered())
    fight([sq_outer_beast[0], sq_outer_beast[1], sq_outer_beast[2]])
    fight([sq_outer_ring[0], sq_outer_ring[1], sq_outer_ring[2]])
    fight([sq_outer_troll[0], sq_outer_troll[1], sq_outer_troll[2], sq_outer_troll[3], sq_outer_troll[4], sq_outer_troll[5]])
    outer_done = true

def outer_cleared():
    return outer_done

def begin_blight():
    sc_blight.wake()

script sc_blight():
    fight([sq_worshipers])
    blight_done = true

def blight_cleared():
    return blight_done

def begin_boss():
    sc_boss.wake()

script sc_boss():
    fight([sq_boss_skivers])
    place_group([sq_kingpin_boss])
    wait_fall(sq_kingpin_boss__knight)
    boss_done = true

def boss_dead():
    return boss_done
