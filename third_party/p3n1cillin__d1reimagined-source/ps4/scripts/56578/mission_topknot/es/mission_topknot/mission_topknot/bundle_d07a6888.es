# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_topknot\mission_topknot\bundle_d07a6888.es
#
# The orb: the bundle 0xd07a6888 (slice set 104; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 104, in that order (the first
# stage's first two minions with two turrets, the Dead King's squad, the first anchor; the second
# stage's minion and anchor; the third stage's two minions and anchor; three nodes of the fourth
# stage's first minion). Which turret squads the first stage's turrets are is read from the names
# (the first two minions'): open. Not written: the other minions, anchors and nodes, the blight
# spawners, the veil, the Dead King's camouflage and teleport destinations, the intro prefab, the
# hop-ons and filters, the inner door device, the monitor, the kickoff trigger and the objectives:
# one run of the live capture does not show them change and what places them is not in the rows.

@activity_bundle(0xd07a6888)
bool opening_done = false
bool closing_done = false
squad stage1_minion1_squad
squad stage1_minion2_squad
squad stage1_minion1_turret_squad
squad stage1_minion2_turret_squad
squad deadking_squad
squad stage1_anchor1_squad
squad stage2_minion1_squad
squad stage2_anchor1_squad
squad stage3_minion1_squad
squad stage3_minion2_squad
squad stage3_anchor1_squad
squad stage4_minion1_node5_squad
squad stage4_minion1_node3_squad
squad stage4_minion1_node2_squad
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
mission_topknot_squadwait cw_13

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_topknot_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == stage1_minion1_squad:
        cw_0.mark()
    if sq == stage1_minion2_squad:
        cw_1.mark()
    if sq == stage1_minion1_turret_squad:
        cw_2.mark()
    if sq == stage1_minion2_turret_squad:
        cw_3.mark()
    if sq == stage1_anchor1_squad:
        cw_4.mark()
    if sq == stage2_minion1_squad:
        cw_5.mark()
    if sq == stage2_anchor1_squad:
        cw_6.mark()
    if sq == stage3_minion1_squad:
        cw_7.mark()
    if sq == stage3_minion2_squad:
        cw_8.mark()
    if sq == stage3_anchor1_squad:
        cw_9.mark()
    if sq == stage4_minion1_node5_squad:
        cw_10.mark()
    if sq == stage4_minion1_node3_squad:
        cw_11.mark()
    if sq == stage4_minion1_node2_squad:
        cw_12.mark()
    if sq == deadking_squad:
        cw_13.mark()
    pass

def squad_gone(sq):
    if sq == stage1_minion1_squad:
        return cw_0.gone(stage1_minion1_squad, "stage1_minion1_squad", false, "")
    if sq == stage1_minion2_squad:
        return cw_1.gone(stage1_minion2_squad, "stage1_minion2_squad", false, "")
    if sq == stage1_minion1_turret_squad:
        return cw_2.gone(stage1_minion1_turret_squad, "stage1_minion1_turret_squad", false, "")
    if sq == stage1_minion2_turret_squad:
        return cw_3.gone(stage1_minion2_turret_squad, "stage1_minion2_turret_squad", false, "")
    if sq == stage1_anchor1_squad:
        return cw_4.gone(stage1_anchor1_squad, "stage1_anchor1_squad", false, "")
    if sq == stage2_minion1_squad:
        return cw_5.gone(stage2_minion1_squad, "stage2_minion1_squad", false, "")
    if sq == stage2_anchor1_squad:
        return cw_6.gone(stage2_anchor1_squad, "stage2_anchor1_squad", false, "")
    if sq == stage3_minion1_squad:
        return cw_7.gone(stage3_minion1_squad, "stage3_minion1_squad", false, "")
    if sq == stage3_minion2_squad:
        return cw_8.gone(stage3_minion2_squad, "stage3_minion2_squad", false, "")
    if sq == stage3_anchor1_squad:
        return cw_9.gone(stage3_anchor1_squad, "stage3_anchor1_squad", false, "")
    if sq == stage4_minion1_node5_squad:
        return cw_10.gone(stage4_minion1_node5_squad, "stage4_minion1_node5_squad", false, "")
    if sq == stage4_minion1_node3_squad:
        return cw_11.gone(stage4_minion1_node3_squad, "stage4_minion1_node3_squad", false, "")
    if sq == stage4_minion1_node2_squad:
        return cw_12.gone(stage4_minion1_node2_squad, "stage4_minion1_node2_squad", true, "in the last fight of this world, before its end")
    if sq == deadking_squad:
        return cw_13.gone(deadking_squad, "deadking_squad", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(stage1_minion1_squad, "stage1_minion1_squad", false, "") or held
        held = cw_1.observe(stage1_minion2_squad, "stage1_minion2_squad", false, "") or held
        held = cw_2.observe(stage1_minion1_turret_squad, "stage1_minion1_turret_squad", false, "") or held
        held = cw_3.observe(stage1_minion2_turret_squad, "stage1_minion2_turret_squad", false, "") or held
        held = cw_4.observe(stage1_anchor1_squad, "stage1_anchor1_squad", false, "") or held
        held = cw_5.observe(stage2_minion1_squad, "stage2_minion1_squad", false, "") or held
        held = cw_6.observe(stage2_anchor1_squad, "stage2_anchor1_squad", false, "") or held
        held = cw_7.observe(stage3_minion1_squad, "stage3_minion1_squad", false, "") or held
        held = cw_8.observe(stage3_minion2_squad, "stage3_minion2_squad", false, "") or held
        held = cw_9.observe(stage3_anchor1_squad, "stage3_anchor1_squad", false, "") or held
        held = cw_10.observe(stage4_minion1_node5_squad, "stage4_minion1_node5_squad", false, "") or held
        held = cw_11.observe(stage4_minion1_node3_squad, "stage4_minion1_node3_squad", false, "") or held
        held = cw_12.observe(stage4_minion1_node2_squad, "stage4_minion1_node2_squad", true, "in the last fight of this world, before its end") or held
        held = cw_13.observe(deadking_squad, "deadking_squad", true, "in the last fight of this world, before its end") or held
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

def begin_opening():
    sc_opening.wake()

# The first stage in the order one run of the live capture shows it change; the placement and the wait between steps are ours, the order is capture.
script sc_opening():
    place_squads([stage1_minion1_squad, stage1_minion2_squad, stage1_minion1_turret_squad, stage1_minion2_turret_squad], [])
    sleep_until(squads_dead([stage1_minion1_squad, stage1_minion2_squad, stage1_minion1_turret_squad, stage1_minion2_turret_squad], []))
    place_squads([deadking_squad], [])
    place_squads([stage1_anchor1_squad], [])
    sleep_until(squads_dead([stage1_anchor1_squad], []))
    opening_done = true

def opening_cleared():
    return opening_done

def begin_closing():
    sc_closing.wake()

# The later stages in the six steps that run shows them change; the placement and the wait between steps are ours, the order is capture.
script sc_closing():
    place_squads([stage2_minion1_squad, stage2_anchor1_squad], [])
    sleep_until(squads_dead([stage2_minion1_squad, stage2_anchor1_squad], []))
    place_squads([stage3_minion1_squad, stage3_minion2_squad], [])
    sleep_until(squads_dead([stage3_minion1_squad, stage3_minion2_squad], []))
    place_squads([stage3_anchor1_squad], [])
    sleep_until(squads_dead([stage3_anchor1_squad], []))
    place_squads([stage4_minion1_node5_squad], [])
    sleep_until(squads_dead([stage4_minion1_node5_squad], []))
    place_squads([stage4_minion1_node3_squad], [])
    sleep_until(squads_dead([stage4_minion1_node3_squad], []))
    place_squads([stage4_minion1_node2_squad], [])
    sleep_until(squads_dead([stage4_minion1_node2_squad], []))
    sleep_until(squads_dead([deadking_squad], []))
    closing_done = true

def closing_cleared():
    return closing_done
