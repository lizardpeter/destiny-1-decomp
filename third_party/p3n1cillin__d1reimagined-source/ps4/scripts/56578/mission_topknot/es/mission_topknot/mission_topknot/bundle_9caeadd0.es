# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_topknot\mission_topknot\bundle_9caeadd0.es
#
# The tower: the bundle 0x9caeadd0 (slice set 136; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 136, in that order (the first
# three door minions, then the sixth and seventh, the first door anchor, the fourth and fifth door
# minions; the visage; the gladiator and the ogre; then the first arena anchor, the first arena
# minion and the fourth arena anchor). The split into the door steps, the visage and the henchmen
# steps is ours. Not written: the other door and arena squads, the portal blight, the lure, the
# immune hop-ons and filters, the performances, the monitors, the triggers and the objectives: one
# run of the live capture does not show them change and what places them is not in the rows.

@activity_bundle(0x9caeadd0)
bool door_done = false
bool henchmen_done = false
squad door_minion1_squad
squad door_minion2_squad
squad door_minion3_squad
squad door_minion6_squad
squad door_minion7_squad
squad door_anchor1_squad
squad door_minion4_squad
squad door_minion5_squad
squad visage_squad
squad gladiator_squad
squad ogre_squad
squad arena_anchor1_squad
squad arena_minion1_squad
squad arena_anchor4_squad
mission_topknot_squadwait cw_0
mission_topknot_squadwait cw_1
mission_topknot_squadwait cw_2
mission_topknot_squadwait cw_3
mission_topknot_squadwait cw_4
mission_topknot_squadwait cw_5
mission_topknot_squadwait cw_6
mission_topknot_squadwait cw_7
mission_topknot_squadwait cw_8
mission_topknot_squadwait cw_9
mission_topknot_squadwait cw_10
mission_topknot_squadwait cw_11
mission_topknot_squadwait cw_12

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_topknot_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == door_minion1_squad:
        cw_0.mark()
    if sq == door_minion2_squad:
        cw_1.mark()
    if sq == door_minion3_squad:
        cw_2.mark()
    if sq == door_minion6_squad:
        cw_3.mark()
    if sq == door_minion7_squad:
        cw_4.mark()
    if sq == door_anchor1_squad:
        cw_5.mark()
    if sq == door_minion4_squad:
        cw_6.mark()
    if sq == door_minion5_squad:
        cw_7.mark()
    if sq == gladiator_squad:
        cw_8.mark()
    if sq == ogre_squad:
        cw_9.mark()
    if sq == arena_anchor1_squad:
        cw_10.mark()
    if sq == arena_minion1_squad:
        cw_11.mark()
    if sq == arena_anchor4_squad:
        cw_12.mark()
    pass

def squad_gone(sq):
    if sq == door_minion1_squad:
        return cw_0.gone(door_minion1_squad, "door_minion1_squad", false, "")
    if sq == door_minion2_squad:
        return cw_1.gone(door_minion2_squad, "door_minion2_squad", false, "")
    if sq == door_minion3_squad:
        return cw_2.gone(door_minion3_squad, "door_minion3_squad", false, "")
    if sq == door_minion6_squad:
        return cw_3.gone(door_minion6_squad, "door_minion6_squad", false, "")
    if sq == door_minion7_squad:
        return cw_4.gone(door_minion7_squad, "door_minion7_squad", false, "")
    if sq == door_anchor1_squad:
        return cw_5.gone(door_anchor1_squad, "door_anchor1_squad", false, "")
    if sq == door_minion4_squad:
        return cw_6.gone(door_minion4_squad, "door_minion4_squad", false, "")
    if sq == door_minion5_squad:
        return cw_7.gone(door_minion5_squad, "door_minion5_squad", false, "")
    if sq == gladiator_squad:
        return cw_8.gone(gladiator_squad, "gladiator_squad", false, "")
    if sq == ogre_squad:
        return cw_9.gone(ogre_squad, "ogre_squad", false, "")
    if sq == arena_anchor1_squad:
        return cw_10.gone(arena_anchor1_squad, "arena_anchor1_squad", false, "")
    if sq == arena_minion1_squad:
        return cw_11.gone(arena_minion1_squad, "arena_minion1_squad", false, "")
    if sq == arena_anchor4_squad:
        return cw_12.gone(arena_anchor4_squad, "arena_anchor4_squad", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(door_minion1_squad, "door_minion1_squad", false, "") or held
        held = cw_1.observe(door_minion2_squad, "door_minion2_squad", false, "") or held
        held = cw_2.observe(door_minion3_squad, "door_minion3_squad", false, "") or held
        held = cw_3.observe(door_minion6_squad, "door_minion6_squad", false, "") or held
        held = cw_4.observe(door_minion7_squad, "door_minion7_squad", false, "") or held
        held = cw_5.observe(door_anchor1_squad, "door_anchor1_squad", false, "") or held
        held = cw_6.observe(door_minion4_squad, "door_minion4_squad", false, "") or held
        held = cw_7.observe(door_minion5_squad, "door_minion5_squad", false, "") or held
        held = cw_8.observe(gladiator_squad, "gladiator_squad", false, "") or held
        held = cw_9.observe(ogre_squad, "ogre_squad", false, "") or held
        held = cw_10.observe(arena_anchor1_squad, "arena_anchor1_squad", false, "") or held
        held = cw_11.observe(arena_minion1_squad, "arena_minion1_squad", false, "") or held
        held = cw_12.observe(arena_anchor4_squad, "arena_anchor4_squad", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_topknot: no squad report from the game yet in this world: waits hold")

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

def begin_door():
    sc_door.wake()

# The door squads in the four steps one run of the live capture shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_door():
    place_squads([door_minion1_squad, door_minion2_squad, door_minion3_squad], [])
    sleep_until(squads_dead([door_minion1_squad, door_minion2_squad, door_minion3_squad], []))
    place_squads([door_minion6_squad, door_minion7_squad], [])
    sleep_until(squads_dead([door_minion6_squad, door_minion7_squad], []))
    place_squads([door_anchor1_squad], [])
    sleep_until(squads_dead([door_anchor1_squad], []))
    place_squads([door_minion4_squad, door_minion5_squad], [])
    sleep_until(squads_dead([door_minion4_squad, door_minion5_squad], []))
    door_done = true

def door_cleared():
    return door_done

def place_visage():
    place_squads([visage_squad], [])

def begin_henchmen():
    sc_henchmen.wake()

# The henchmen and arena squads in the order that run shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_henchmen():
    place_squads([gladiator_squad, ogre_squad], [])
    sleep_until(squads_dead([gladiator_squad, ogre_squad], []))
    place_squads([arena_anchor1_squad], [])
    sleep_until(squads_dead([arena_anchor1_squad], []))
    place_squads([arena_minion1_squad], [])
    sleep_until(squads_dead([arena_minion1_squad], []))
    place_squads([arena_anchor4_squad], [])
    sleep_until(squads_dead([arena_anchor4_squad], []))
    henchmen_done = true

def henchmen_cleared():
    return henchmen_done
