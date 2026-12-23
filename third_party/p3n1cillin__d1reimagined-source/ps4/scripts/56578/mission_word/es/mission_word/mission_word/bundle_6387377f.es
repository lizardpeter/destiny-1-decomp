# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_word\mission_word\bundle_6387377f.es
#
# The clues: the bundle 0x6387377f (slice set 136; no name found for it). Written: the nine hive
# squads of the containers (the array sq_dock_hive), placed together (ours). Not written: the nine
# container doors and their action points, the explosion sequence, the ghost scan, axe and lock
# objects, the two clue loot rows, the clues objective, the squad group, the firing areas and
# influencer sets: nothing says what places them.

@activity_bundle(0x6387377f)
bool clues_done = false
static_array<squad, 9> sq_dock_hive
objective obj_containers_clues
mission_word_squadwait cw_0
mission_word_squadwait cw_1
mission_word_squadwait cw_2
mission_word_squadwait cw_3
mission_word_squadwait cw_4
mission_word_squadwait cw_5
mission_word_squadwait cw_6
mission_word_squadwait cw_7
mission_word_squadwait cw_8

def arm_squad(sq):
    sq.set_objective(obj_containers_clues)

# The wait on a squad (ours, see mission_word_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_dock_hive[0]:
        cw_0.mark()
    if sq == sq_dock_hive[1]:
        cw_1.mark()
    if sq == sq_dock_hive[2]:
        cw_2.mark()
    if sq == sq_dock_hive[3]:
        cw_3.mark()
    if sq == sq_dock_hive[4]:
        cw_4.mark()
    if sq == sq_dock_hive[5]:
        cw_5.mark()
    if sq == sq_dock_hive[6]:
        cw_6.mark()
    if sq == sq_dock_hive[7]:
        cw_7.mark()
    if sq == sq_dock_hive[8]:
        cw_8.mark()
    pass

def squad_gone(sq):
    if sq == sq_dock_hive[0]:
        return cw_0.gone(sq_dock_hive[0], "sq_dock_hive[0]", false, "")
    if sq == sq_dock_hive[1]:
        return cw_1.gone(sq_dock_hive[1], "sq_dock_hive[1]", false, "")
    if sq == sq_dock_hive[2]:
        return cw_2.gone(sq_dock_hive[2], "sq_dock_hive[2]", false, "")
    if sq == sq_dock_hive[3]:
        return cw_3.gone(sq_dock_hive[3], "sq_dock_hive[3]", false, "")
    if sq == sq_dock_hive[4]:
        return cw_4.gone(sq_dock_hive[4], "sq_dock_hive[4]", false, "")
    if sq == sq_dock_hive[5]:
        return cw_5.gone(sq_dock_hive[5], "sq_dock_hive[5]", false, "")
    if sq == sq_dock_hive[6]:
        return cw_6.gone(sq_dock_hive[6], "sq_dock_hive[6]", false, "")
    if sq == sq_dock_hive[7]:
        return cw_7.gone(sq_dock_hive[7], "sq_dock_hive[7]", false, "")
    if sq == sq_dock_hive[8]:
        return cw_8.gone(sq_dock_hive[8], "sq_dock_hive[8]", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_dock_hive[0], "sq_dock_hive[0]", false, "") or held
        held = cw_1.observe(sq_dock_hive[1], "sq_dock_hive[1]", false, "") or held
        held = cw_2.observe(sq_dock_hive[2], "sq_dock_hive[2]", false, "") or held
        held = cw_3.observe(sq_dock_hive[3], "sq_dock_hive[3]", false, "") or held
        held = cw_4.observe(sq_dock_hive[4], "sq_dock_hive[4]", false, "") or held
        held = cw_5.observe(sq_dock_hive[5], "sq_dock_hive[5]", false, "") or held
        held = cw_6.observe(sq_dock_hive[6], "sq_dock_hive[6]", false, "") or held
        held = cw_7.observe(sq_dock_hive[7], "sq_dock_hive[7]", false, "") or held
        held = cw_8.observe(sq_dock_hive[8], "sq_dock_hive[8]", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_word: no squad report from the game yet in this world: waits hold")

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

def begin_clues():
    sc_clues.wake()

script sc_clues():
    place_squads([], [sq_dock_hive])
    sleep_until(squads_dead([], [sq_dock_hive]))
    clues_done = true

def clues_cleared():
    return clues_done
