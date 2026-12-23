# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_kingpin\strike_kingpin\strike_kingpin_wisdom.es
#
# The Hall of Wisdom: the encounter of goto_wisdom, in the bundle strike_kingpin_wisdom (group
# id 0xfd4a8ee2, slice set 104, region wisdom). The entrance squads at the entrance volume
# (pt_enter), the centre, accelerator, sniper and ramp squads at the centre volume (pt_center),
# and the reactor squads at the reactor volume (pt_center_reactor). Only the Taken squads are
# placed; the bundle holds a Hive twin of each (sq_reactor_hive_*, sq_entrance_hive_*,
# sq_hive_center and so on) and a second objective for it (obj_hive_wisdom), which of the two
# the strike plays is open. Authored from the row names; the order of the squads is ours. Not
# written: the twenty-four blight polyp prefabs, the accelerator monitor and volume
# (pm_accelerator, tv_accelerator), the kill volumes and the Taken effect object.

@activity_bundle("strike_kingpin_wisdom")
bool fight_done = false
squad sq_reactor_revenant
squad sq_reactor_ripper
static_array<squad, 2> sq_reactor_necromancer
static_array<squad, 2> sq_reactor_shadow_thrall
squad sq_entrance_anchor
squad sq_entrance_shadow_thrall
static_array<squad, 2> sq_entrance_side
static_array<squad, 2> sq_entrance_forward
static_array<squad, 2> sq_accelerator
static_array<squad, 2> sq_sneaky_sniper
squad sq_center
squad sq_center_door
static_array<squad, 2> sq_ramp
trigger_volume tv_enter
player_trigger pt_enter bind(tv_enter)
trigger_volume tv_center
player_trigger pt_center bind(tv_center)
trigger_volume tv_center_reactor
player_trigger pt_center_reactor bind(tv_center_reactor)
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
strike_kingpin_squadwait cw_14
strike_kingpin_squadwait cw_15
strike_kingpin_squadwait cw_16
strike_kingpin_squadwait cw_17
strike_kingpin_squadwait cw_18
strike_kingpin_squadwait cw_19

# The wait on a squad (ours, see strike_kingpin_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_entrance_anchor:
        cw_0.mark()
    if sq == sq_entrance_shadow_thrall:
        cw_1.mark()
    if sq == sq_entrance_side[0]:
        cw_2.mark()
    if sq == sq_entrance_side[1]:
        cw_3.mark()
    if sq == sq_entrance_forward[0]:
        cw_4.mark()
    if sq == sq_entrance_forward[1]:
        cw_5.mark()
    if sq == sq_accelerator[0]:
        cw_6.mark()
    if sq == sq_accelerator[1]:
        cw_7.mark()
    if sq == sq_sneaky_sniper[0]:
        cw_8.mark()
    if sq == sq_sneaky_sniper[1]:
        cw_9.mark()
    if sq == sq_center:
        cw_10.mark()
    if sq == sq_center_door:
        cw_11.mark()
    if sq == sq_ramp[0]:
        cw_12.mark()
    if sq == sq_ramp[1]:
        cw_13.mark()
    if sq == sq_reactor_revenant:
        cw_14.mark()
    if sq == sq_reactor_ripper:
        cw_15.mark()
    if sq == sq_reactor_necromancer[0]:
        cw_16.mark()
    if sq == sq_reactor_necromancer[1]:
        cw_17.mark()
    if sq == sq_reactor_shadow_thrall[0]:
        cw_18.mark()
    if sq == sq_reactor_shadow_thrall[1]:
        cw_19.mark()
    pass

def squad_gone(sq):
    if sq == sq_entrance_anchor:
        return cw_0.gone(sq_entrance_anchor, "sq_entrance_anchor", false, "")
    if sq == sq_entrance_shadow_thrall:
        return cw_1.gone(sq_entrance_shadow_thrall, "sq_entrance_shadow_thrall", false, "")
    if sq == sq_entrance_side[0]:
        return cw_2.gone(sq_entrance_side[0], "sq_entrance_side[0]", false, "")
    if sq == sq_entrance_side[1]:
        return cw_3.gone(sq_entrance_side[1], "sq_entrance_side[1]", false, "")
    if sq == sq_entrance_forward[0]:
        return cw_4.gone(sq_entrance_forward[0], "sq_entrance_forward[0]", false, "")
    if sq == sq_entrance_forward[1]:
        return cw_5.gone(sq_entrance_forward[1], "sq_entrance_forward[1]", false, "")
    if sq == sq_accelerator[0]:
        return cw_6.gone(sq_accelerator[0], "sq_accelerator[0]", false, "")
    if sq == sq_accelerator[1]:
        return cw_7.gone(sq_accelerator[1], "sq_accelerator[1]", false, "")
    if sq == sq_sneaky_sniper[0]:
        return cw_8.gone(sq_sneaky_sniper[0], "sq_sneaky_sniper[0]", false, "")
    if sq == sq_sneaky_sniper[1]:
        return cw_9.gone(sq_sneaky_sniper[1], "sq_sneaky_sniper[1]", false, "")
    if sq == sq_center:
        return cw_10.gone(sq_center, "sq_center", false, "")
    if sq == sq_center_door:
        return cw_11.gone(sq_center_door, "sq_center_door", false, "")
    if sq == sq_ramp[0]:
        return cw_12.gone(sq_ramp[0], "sq_ramp[0]", false, "")
    if sq == sq_ramp[1]:
        return cw_13.gone(sq_ramp[1], "sq_ramp[1]", false, "")
    if sq == sq_reactor_revenant:
        return cw_14.gone(sq_reactor_revenant, "sq_reactor_revenant", false, "")
    if sq == sq_reactor_ripper:
        return cw_15.gone(sq_reactor_ripper, "sq_reactor_ripper", false, "")
    if sq == sq_reactor_necromancer[0]:
        return cw_16.gone(sq_reactor_necromancer[0], "sq_reactor_necromancer[0]", false, "")
    if sq == sq_reactor_necromancer[1]:
        return cw_17.gone(sq_reactor_necromancer[1], "sq_reactor_necromancer[1]", false, "")
    if sq == sq_reactor_shadow_thrall[0]:
        return cw_18.gone(sq_reactor_shadow_thrall[0], "sq_reactor_shadow_thrall[0]", false, "")
    if sq == sq_reactor_shadow_thrall[1]:
        return cw_19.gone(sq_reactor_shadow_thrall[1], "sq_reactor_shadow_thrall[1]", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_entrance_anchor, "sq_entrance_anchor", false, "") or held
        held = cw_1.observe(sq_entrance_shadow_thrall, "sq_entrance_shadow_thrall", false, "") or held
        held = cw_2.observe(sq_entrance_side[0], "sq_entrance_side[0]", false, "") or held
        held = cw_3.observe(sq_entrance_side[1], "sq_entrance_side[1]", false, "") or held
        held = cw_4.observe(sq_entrance_forward[0], "sq_entrance_forward[0]", false, "") or held
        held = cw_5.observe(sq_entrance_forward[1], "sq_entrance_forward[1]", false, "") or held
        held = cw_6.observe(sq_accelerator[0], "sq_accelerator[0]", false, "") or held
        held = cw_7.observe(sq_accelerator[1], "sq_accelerator[1]", false, "") or held
        held = cw_8.observe(sq_sneaky_sniper[0], "sq_sneaky_sniper[0]", false, "") or held
        held = cw_9.observe(sq_sneaky_sniper[1], "sq_sneaky_sniper[1]", false, "") or held
        held = cw_10.observe(sq_center, "sq_center", false, "") or held
        held = cw_11.observe(sq_center_door, "sq_center_door", false, "") or held
        held = cw_12.observe(sq_ramp[0], "sq_ramp[0]", false, "") or held
        held = cw_13.observe(sq_ramp[1], "sq_ramp[1]", false, "") or held
        held = cw_14.observe(sq_reactor_revenant, "sq_reactor_revenant", false, "") or held
        held = cw_15.observe(sq_reactor_ripper, "sq_reactor_ripper", false, "") or held
        held = cw_16.observe(sq_reactor_necromancer[0], "sq_reactor_necromancer[0]", false, "") or held
        held = cw_17.observe(sq_reactor_necromancer[1], "sq_reactor_necromancer[1]", false, "") or held
        held = cw_18.observe(sq_reactor_shadow_thrall[0], "sq_reactor_shadow_thrall[0]", false, "") or held
        held = cw_19.observe(sq_reactor_shadow_thrall[1], "sq_reactor_shadow_thrall[1]", false, "") or held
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
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_enter.reset()
    pt_center.reset()
    pt_center_reactor.reset()
    sleep_until(pt_enter.is_triggered())
    fight([sq_entrance_anchor, sq_entrance_shadow_thrall, sq_entrance_side[0], sq_entrance_side[1], sq_entrance_forward[0], sq_entrance_forward[1]])
    sleep_until(pt_center.is_triggered())
    fight([sq_accelerator[0], sq_accelerator[1], sq_sneaky_sniper[0], sq_sneaky_sniper[1], sq_center, sq_center_door, sq_ramp[0], sq_ramp[1]])
    sleep_until(pt_center_reactor.is_triggered())
    fight([sq_reactor_revenant, sq_reactor_ripper, sq_reactor_necromancer[0], sq_reactor_necromancer[1], sq_reactor_shadow_thrall[0], sq_reactor_shadow_thrall[1]])
    fight_done = true

def fight_cleared():
    return fight_done
