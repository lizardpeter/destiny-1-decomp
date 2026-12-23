# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_elevator\mission_elevator\bundle_4a0f2dd9.es
#
# The blast: the bundle 0x4a0f2dd9 (slice set 16; no name found for it). Written: the squads one
# run of the live capture shows change, in that order: the Fallen dropship squad; the left and
# right Taken snipers; the left and right Taken squads; the centre anchor. Not written: the
# initial Fallen and Taken squads, the mid snipers, the skiff, the blight prefabs, the schism loop
# objects, the Taken fx object, the blight trigger, the dropship's entry and exit paths, the
# firing areas and the squad groups: one run of the live capture does not show them change and
# what places them is not in the rows.

@activity_bundle(0x4a0f2dd9)
bool start_done = false
bool second_done = false
squad dropship_fallen_squad
squad taken_sniper_left_squad
squad taken_sniper_right_squad
squad taken_left_squad01
squad taken_right_squad01
squad center_anchor_squad
objective mission_elevator_blast_objective
mission_elevator_squadwait cw_0
mission_elevator_squadwait cw_1
mission_elevator_squadwait cw_2

def arm_squad(sq):
    sq.set_objective(mission_elevator_blast_objective)

# The wait on a squad (ours, see mission_elevator_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == taken_left_squad01:
        cw_0.mark()
    if sq == taken_right_squad01:
        cw_1.mark()
    if sq == center_anchor_squad:
        cw_2.mark()
    pass

def squad_gone(sq):
    if sq == taken_left_squad01:
        return cw_0.gone(taken_left_squad01, "taken_left_squad01", false, "")
    if sq == taken_right_squad01:
        return cw_1.gone(taken_right_squad01, "taken_right_squad01", false, "")
    if sq == center_anchor_squad:
        return cw_2.gone(center_anchor_squad, "center_anchor_squad", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(taken_left_squad01, "taken_left_squad01", false, "") or held
        held = cw_1.observe(taken_right_squad01, "taken_right_squad01", false, "") or held
        held = cw_2.observe(center_anchor_squad, "center_anchor_squad", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_elevator: no squad report from the game yet in this world: waits hold")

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

def begin_start():
    sc_start.wake()

script sc_start():
    place_squads([dropship_fallen_squad], [])
    place_squads([taken_sniper_left_squad, taken_sniper_right_squad], [])
    start_done = true

def start_cleared():
    return start_done

def begin_second():
    sc_second.wake()

script sc_second():
    place_squads([taken_left_squad01, taken_right_squad01], [])
    sleep_until(squads_dead([taken_left_squad01, taken_right_squad01], []))
    place_squads([center_anchor_squad], [])
    sleep_until(squads_dead([center_anchor_squad], []))
    second_done = true

def second_cleared():
    return second_done
