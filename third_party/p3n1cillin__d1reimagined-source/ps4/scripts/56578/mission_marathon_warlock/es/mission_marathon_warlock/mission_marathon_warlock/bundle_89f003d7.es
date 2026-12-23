# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_marathon_warlock\mission_marathon_warlock\bundle_89f003d7.es
#
# The meditation sites: the bundle 0x89f003d7 (slice set 0; no name found for it). Written: the
# eight ambient squads, the three meditation sites (each its effect object, its initial dropship
# squad, its initial squad and its encounter trigger with its volume) and the alpha, beta and
# gamma arc wave objects (seven each). The three sites in the order of their numbers, the dropship
# placed before the trigger and the squad after it, and the waves one after the other are ours
# (inferred from the names). Not written: the respawn squads and their dropships, the pilots, the
# ambient and meditation squad groups, the meditation progress monitors and volumes, the later
# meditation sequences, the firing areas and influencer sets, the kill volumes and the two
# objectives: nothing says what places them.

@activity_bundle(0x89f003d7)
bool waves_done = false
bool ambient_done = false
bool site1_done = false
bool site2_done = false
bool site3_done = false
trigger_volume _tr_meditate_site_encounter_volume_1
player_trigger pt_meditate_site_encounter_1 bind(_tr_meditate_site_encounter_volume_1)
trigger_volume _tr_meditate_site_encounter_volume_2
player_trigger pt_meditate_site_encounter_2 bind(_tr_meditate_site_encounter_volume_2)
trigger_volume _tr_meditate_site_encounter_volume_3
player_trigger pt_meditate_site_encounter_3 bind(_tr_meditate_site_encounter_volume_3)
static_array<object, 7> _o_arc_wave_alpha
static_array<object, 7> _o_arc_wave_beta
static_array<object, 7> _o_arc_wave_gamma
squad _sq_ambient_inside_main_room_bottom
squad _sq_ambient_inside_main_room_top_snipers
squad _sq_ambient_inside_main_room_stairs_minotaur
squad _sq_ambient_outside_front_above_hall_fodder
squad _sq_ambient_outside_front_fodder
squad _sq_ambient_outside_rear_snipers
squad _sq_ambient_outside_mid_stairs_goblins
squad _sq_ambient_outside_rear_ground_harpies
object _o_meditate_pfx_1
squad _sq_dropship_squad_1_initial
squad _sq_meditate_site_1_initial
object _o_meditate_pfx_2
squad _sq_dropship_squad_2_initial
squad _sq_meditate_site_2_initial
object _o_meditate_pfx_3
squad _sq_dropship_squad_3_initial
squad _sq_meditate_site_3_initial
mission_marathon_warlock_squadwait cw_0
mission_marathon_warlock_squadwait cw_1
mission_marathon_warlock_squadwait cw_2

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_marathon_warlock_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == _sq_meditate_site_1_initial:
        cw_0.mark()
    if sq == _sq_meditate_site_2_initial:
        cw_1.mark()
    if sq == _sq_meditate_site_3_initial:
        cw_2.mark()
    pass

def squad_gone(sq):
    if sq == _sq_meditate_site_1_initial:
        return cw_0.gone(_sq_meditate_site_1_initial, "_sq_meditate_site_1_initial", false, "")
    if sq == _sq_meditate_site_2_initial:
        return cw_1.gone(_sq_meditate_site_2_initial, "_sq_meditate_site_2_initial", false, "")
    if sq == _sq_meditate_site_3_initial:
        return cw_2.gone(_sq_meditate_site_3_initial, "_sq_meditate_site_3_initial", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(_sq_meditate_site_1_initial, "_sq_meditate_site_1_initial", false, "") or held
        held = cw_1.observe(_sq_meditate_site_2_initial, "_sq_meditate_site_2_initial", false, "") or held
        held = cw_2.observe(_sq_meditate_site_3_initial, "_sq_meditate_site_3_initial", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_marathon_warlock: no squad report from the game yet in this world: waits hold")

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

def create_all(objs):
    for o in objs:
        o.create()

def begin_ambient():
    sc_ambient.wake()

script sc_ambient():
    place_squads([_sq_ambient_inside_main_room_bottom, _sq_ambient_inside_main_room_top_snipers, _sq_ambient_inside_main_room_stairs_minotaur, _sq_ambient_outside_front_above_hall_fodder, _sq_ambient_outside_front_fodder, _sq_ambient_outside_rear_snipers, _sq_ambient_outside_mid_stairs_goblins, _sq_ambient_outside_rear_ground_harpies], [])
    ambient_done = true

def ambient_cleared():
    return ambient_done

def begin_site1():
    sc_site1.wake()

script sc_site1():
    _o_meditate_pfx_1.create()
    place_squads([_sq_dropship_squad_1_initial], [])
    pt_meditate_site_encounter_1.reset()
    sleep_until(pt_meditate_site_encounter_1.is_triggered())
    place_squads([_sq_meditate_site_1_initial], [])
    sleep_until(squads_dead([_sq_meditate_site_1_initial], []))
    site1_done = true

def site1_cleared():
    return site1_done

def begin_site2():
    sc_site2.wake()

script sc_site2():
    _o_meditate_pfx_2.create()
    place_squads([_sq_dropship_squad_2_initial], [])
    pt_meditate_site_encounter_2.reset()
    sleep_until(pt_meditate_site_encounter_2.is_triggered())
    place_squads([_sq_meditate_site_2_initial], [])
    sleep_until(squads_dead([_sq_meditate_site_2_initial], []))
    site2_done = true

def site2_cleared():
    return site2_done

def begin_site3():
    sc_site3.wake()

script sc_site3():
    _o_meditate_pfx_3.create()
    place_squads([_sq_dropship_squad_3_initial], [])
    pt_meditate_site_encounter_3.reset()
    sleep_until(pt_meditate_site_encounter_3.is_triggered())
    place_squads([_sq_meditate_site_3_initial], [])
    sleep_until(squads_dead([_sq_meditate_site_3_initial], []))
    site3_done = true

def site3_cleared():
    return site3_done

def begin_waves():
    sc_waves.wake()

script sc_waves():
    create_all(_o_arc_wave_alpha)
    sleep(5)  # open value: ours, the pause between the waves
    create_all(_o_arc_wave_beta)
    sleep(5)  # open value: ours, the pause between the waves
    create_all(_o_arc_wave_gamma)
    waves_done = true

def waves_cleared():
    return waves_done
