# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_turtle_dlc03\strike_turtle_dlc03\enc_turtle_lowercitadel_dlc03.es
#
# The lower citadel: the encounter of phase02, in the bundle enc_turtle_lowercitadel_dlc03 (slice
# set 40). The hall (wizards, fodder, captains, Fallen), the floor (boomers, fodder, snipers) and
# its reinforcements, the balcony (knights, fodder, wizards), the skiff ambush with its shanks,
# the agitator wizards and the tomb wizard, and the two door blockers. The rows hold Hive and
# Fallen squads side by side with no suffix to tell the variants apart, so all of them are placed.
# Authored from the row names; the order is ours. Not written: the two seraph turrets, the
# grounded hop-on and its trigger, the bone traps, the tendril clouds, the cutter-platform
# objects, the cutter-start monitor, the no-spawn and spawn-override volumes, the kill volumes,
# the ammo drops and the squad groups (the rows list no children).

@activity_bundle("enc_turtle_lowercitadel_dlc03")
bool lower_done = false
trigger_volume tv_floor_reinf
player_trigger pt_floor_reinf bind(tv_floor_reinf)
trigger_volume tv_skiff_reinf
player_trigger pt_skiff_reinf bind(tv_skiff_reinf)
trigger_volume tv_door_blockers
player_trigger pt_door_blockers bind(tv_door_blockers)
squad_member sq_tomb_wizard__wizard
squad sq_hall_wizard
squad sq_hall_fodder
squad sq_hall_captain
squad sq_hall_fallen_fodder
squad sq_hall_fallen
squad sq_floor_boomer
squad sq_floor_fodder
squad sq_floor_sniper
squad sq_floor_fallen_fodder
squad sq_floor_reinf
squad sq_floor_fallen_reinf
squad sq_hall_reinf
squad sq_hall_fallen_reinf
squad sq_balcony_knight
squad sq_balcony_fodder
squad sq_balcony_wizard
squad sq_balcony_hive_fodder
squad sq_skiff_pilot
squad sq_skiff_fallen
squad sq_skiff_ambush_pilot
squad sq_ambush_shanks
squad sq_agitators_wizard
squad sq_tomb_wizard
squad sq_blocker_hive
squad sq_blocker_fallen
strike_turtle_dlc03_squadwait cw_0
strike_turtle_dlc03_squadwait cw_1
strike_turtle_dlc03_squadwait cw_2
strike_turtle_dlc03_squadwait cw_3
strike_turtle_dlc03_squadwait cw_4
strike_turtle_dlc03_squadwait cw_5
strike_turtle_dlc03_squadwait cw_6
strike_turtle_dlc03_squadwait cw_7
strike_turtle_dlc03_squadwait cw_8
strike_turtle_dlc03_squadwait cw_9
strike_turtle_dlc03_squadwait cw_10
strike_turtle_dlc03_squadwait cw_11
strike_turtle_dlc03_squadwait cw_12
strike_turtle_dlc03_squadwait cw_13
strike_turtle_dlc03_squadwait cw_14
strike_turtle_dlc03_squadwait cw_15
strike_turtle_dlc03_squadwait cw_16
strike_turtle_dlc03_squadwait cw_17
strike_turtle_dlc03_squadwait cw_18
strike_turtle_dlc03_squadwait cw_19
strike_turtle_dlc03_squadwait cw_20
strike_turtle_dlc03_squadwait cw_21
strike_turtle_dlc03_squadwait cw_22
strike_turtle_dlc03_squadwait cw_23
strike_turtle_dlc03_squadwait cw_24

def arm_squad(sq):
    pass

# The wait on a squad (ours, see strike_turtle_dlc03_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_hall_wizard:
        cw_0.mark()
    if sq == sq_hall_fodder:
        cw_1.mark()
    if sq == sq_hall_captain:
        cw_2.mark()
    if sq == sq_hall_fallen_fodder:
        cw_3.mark()
    if sq == sq_hall_fallen:
        cw_4.mark()
    if sq == sq_floor_boomer:
        cw_5.mark()
    if sq == sq_floor_fodder:
        cw_6.mark()
    if sq == sq_floor_sniper:
        cw_7.mark()
    if sq == sq_floor_fallen_fodder:
        cw_8.mark()
    if sq == sq_floor_reinf:
        cw_9.mark()
    if sq == sq_floor_fallen_reinf:
        cw_10.mark()
    if sq == sq_hall_reinf:
        cw_11.mark()
    if sq == sq_hall_fallen_reinf:
        cw_12.mark()
    if sq == sq_balcony_knight:
        cw_13.mark()
    if sq == sq_balcony_fodder:
        cw_14.mark()
    if sq == sq_balcony_wizard:
        cw_15.mark()
    if sq == sq_balcony_hive_fodder:
        cw_16.mark()
    if sq == sq_skiff_pilot:
        cw_17.mark()
    if sq == sq_skiff_fallen:
        cw_18.mark()
    if sq == sq_skiff_ambush_pilot:
        cw_19.mark()
    if sq == sq_ambush_shanks:
        cw_20.mark()
    if sq == sq_agitators_wizard:
        cw_21.mark()
    if sq == sq_tomb_wizard:
        cw_22.mark()
    if sq == sq_blocker_hive:
        cw_23.mark()
    if sq == sq_blocker_fallen:
        cw_24.mark()
    pass

def squad_gone(sq):
    if sq == sq_hall_wizard:
        return cw_0.gone(sq_hall_wizard, "sq_hall_wizard", false, "")
    if sq == sq_hall_fodder:
        return cw_1.gone(sq_hall_fodder, "sq_hall_fodder", false, "")
    if sq == sq_hall_captain:
        return cw_2.gone(sq_hall_captain, "sq_hall_captain", false, "")
    if sq == sq_hall_fallen_fodder:
        return cw_3.gone(sq_hall_fallen_fodder, "sq_hall_fallen_fodder", false, "")
    if sq == sq_hall_fallen:
        return cw_4.gone(sq_hall_fallen, "sq_hall_fallen", false, "")
    if sq == sq_floor_boomer:
        return cw_5.gone(sq_floor_boomer, "sq_floor_boomer", false, "")
    if sq == sq_floor_fodder:
        return cw_6.gone(sq_floor_fodder, "sq_floor_fodder", false, "")
    if sq == sq_floor_sniper:
        return cw_7.gone(sq_floor_sniper, "sq_floor_sniper", false, "")
    if sq == sq_floor_fallen_fodder:
        return cw_8.gone(sq_floor_fallen_fodder, "sq_floor_fallen_fodder", false, "")
    if sq == sq_floor_reinf:
        return cw_9.gone(sq_floor_reinf, "sq_floor_reinf", false, "")
    if sq == sq_floor_fallen_reinf:
        return cw_10.gone(sq_floor_fallen_reinf, "sq_floor_fallen_reinf", false, "")
    if sq == sq_hall_reinf:
        return cw_11.gone(sq_hall_reinf, "sq_hall_reinf", false, "")
    if sq == sq_hall_fallen_reinf:
        return cw_12.gone(sq_hall_fallen_reinf, "sq_hall_fallen_reinf", false, "")
    if sq == sq_balcony_knight:
        return cw_13.gone(sq_balcony_knight, "sq_balcony_knight", false, "")
    if sq == sq_balcony_fodder:
        return cw_14.gone(sq_balcony_fodder, "sq_balcony_fodder", false, "")
    if sq == sq_balcony_wizard:
        return cw_15.gone(sq_balcony_wizard, "sq_balcony_wizard", false, "")
    if sq == sq_balcony_hive_fodder:
        return cw_16.gone(sq_balcony_hive_fodder, "sq_balcony_hive_fodder", false, "")
    if sq == sq_skiff_pilot:
        return cw_17.skip("sq_skiff_pilot")
    if sq == sq_skiff_fallen:
        return cw_18.gone(sq_skiff_fallen, "sq_skiff_fallen", false, "")
    if sq == sq_skiff_ambush_pilot:
        return cw_19.skip("sq_skiff_ambush_pilot")
    if sq == sq_ambush_shanks:
        return cw_20.gone(sq_ambush_shanks, "sq_ambush_shanks", false, "")
    if sq == sq_agitators_wizard:
        return cw_21.gone(sq_agitators_wizard, "sq_agitators_wizard", false, "")
    if sq == sq_tomb_wizard:
        return cw_22.gone(sq_tomb_wizard, "sq_tomb_wizard", false, "")
    if sq == sq_blocker_hive:
        return cw_23.gone(sq_blocker_hive, "sq_blocker_hive", false, "")
    if sq == sq_blocker_fallen:
        return cw_24.gone(sq_blocker_fallen, "sq_blocker_fallen", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_hall_wizard, "sq_hall_wizard", false, "") or held
        held = cw_1.observe(sq_hall_fodder, "sq_hall_fodder", false, "") or held
        held = cw_2.observe(sq_hall_captain, "sq_hall_captain", false, "") or held
        held = cw_3.observe(sq_hall_fallen_fodder, "sq_hall_fallen_fodder", false, "") or held
        held = cw_4.observe(sq_hall_fallen, "sq_hall_fallen", false, "") or held
        held = cw_5.observe(sq_floor_boomer, "sq_floor_boomer", false, "") or held
        held = cw_6.observe(sq_floor_fodder, "sq_floor_fodder", false, "") or held
        held = cw_7.observe(sq_floor_sniper, "sq_floor_sniper", false, "") or held
        held = cw_8.observe(sq_floor_fallen_fodder, "sq_floor_fallen_fodder", false, "") or held
        held = cw_9.observe(sq_floor_reinf, "sq_floor_reinf", false, "") or held
        held = cw_10.observe(sq_floor_fallen_reinf, "sq_floor_fallen_reinf", false, "") or held
        held = cw_11.observe(sq_hall_reinf, "sq_hall_reinf", false, "") or held
        held = cw_12.observe(sq_hall_fallen_reinf, "sq_hall_fallen_reinf", false, "") or held
        held = cw_13.observe(sq_balcony_knight, "sq_balcony_knight", false, "") or held
        held = cw_14.observe(sq_balcony_fodder, "sq_balcony_fodder", false, "") or held
        held = cw_15.observe(sq_balcony_wizard, "sq_balcony_wizard", false, "") or held
        held = cw_16.observe(sq_balcony_hive_fodder, "sq_balcony_hive_fodder", false, "") or held
        held = cw_18.observe(sq_skiff_fallen, "sq_skiff_fallen", false, "") or held
        held = cw_20.observe(sq_ambush_shanks, "sq_ambush_shanks", false, "") or held
        held = cw_21.observe(sq_agitators_wizard, "sq_agitators_wizard", false, "") or held
        held = cw_22.observe(sq_tomb_wizard, "sq_tomb_wizard", false, "") or held
        held = cw_23.observe(sq_blocker_hive, "sq_blocker_hive", false, "") or held
        held = cw_24.observe(sq_blocker_fallen, "sq_blocker_fallen", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_turtle_dlc03: no squad report from the game yet in this world: waits hold")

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

def begin_hall():
    sc_lower.wake()

script sc_lower():
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_floor_reinf.reset()
    pt_skiff_reinf.reset()
    pt_door_blockers.reset()
    fight([sq_hall_wizard, sq_hall_fodder, sq_hall_captain, sq_hall_fallen_fodder, sq_hall_fallen], [])
    fight([sq_floor_boomer, sq_floor_fodder, sq_floor_sniper, sq_floor_fallen_fodder], [])
    sleep_until(pt_floor_reinf.is_triggered())
    fight([sq_floor_reinf, sq_floor_fallen_reinf, sq_hall_reinf, sq_hall_fallen_reinf], [])
    fight([sq_balcony_knight, sq_balcony_fodder, sq_balcony_wizard, sq_balcony_hive_fodder], [])
    sleep_until(pt_skiff_reinf.is_triggered())
    fight([sq_skiff_pilot, sq_skiff_fallen, sq_skiff_ambush_pilot, sq_ambush_shanks], [])
    sleep_until(pt_door_blockers.is_triggered())
    place_squads([sq_agitators_wizard, sq_tomb_wizard, sq_blocker_hive, sq_blocker_fallen], [])
    wait_fall(sq_tomb_wizard__wizard)
    sleep_until(squads_dead([sq_agitators_wizard, sq_tomb_wizard, sq_blocker_hive, sq_blocker_fallen], []))
    lower_done = true

def lower_cleared():
    return lower_done
