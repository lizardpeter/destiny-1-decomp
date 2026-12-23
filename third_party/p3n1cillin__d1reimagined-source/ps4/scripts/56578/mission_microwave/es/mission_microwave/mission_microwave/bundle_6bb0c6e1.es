# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_microwave\mission_microwave\bundle_6bb0c6e1.es
#
# The base: the bundle 0x6bb0c6e1 (slice set 8; no name found for it). The order of its encounters
# in the script (d, then c, then the boss) is from one live capture (51539). Written: encounter c
# (two wizard squads, the shadow squad, two psion squads, the centurion squad, the four polyps and
# the encounter's own polyp, its trigger with its volume), encounter d (primary, anchor and
# secondary squads and the spawn owner), and the boss (the boss squad, its minions, the three
# waves, the quest, shadow, turret and ammo owner squads, the mines, the thermal vents, the
# darkness pools and the shade spawner). The order of the encounters (d, c, then the boss), the
# waves one after the other and what is placed with the boss are ours (inferred from the names).
# Not written: the floor toggles and volumes, the boss's teleport points and performance, the
# hop-on and its filter, the firing areas and influencer sets, the squad groups, the utility rows
# and the objectives: nothing says what places them.

@activity_bundle(0x6bb0c6e1)
bool c_done = false
bool d_done = false
bool boss_done = false
trigger_volume encounter_c_trigger_volume
player_trigger encounter_c_trigger bind(encounter_c_trigger_volume)
object taken_fx_object
static_array<object, 12> thermal_vent_objects
static_array<object, 12> mine_objects
object darkness_pool_high_object
object darkness_pool_low_object
object shade_spawner_object
static_array<squad, 2> encounter_c_wizard_squads
squad encounter_c_shadow_squad
static_array<squad, 2> encounter_c_psion_squads
squad encounter_c_centurion_squad
static_array<squad, 4> encounter_d_primary_squads
squad encounter_d_spawn_owner_squad
static_array<squad, 3> encounter_d_secondary_squads
static_array<squad, 2> encounter_d_anchor_squads
squad boss_squad
squad boss_shadow_squad
squad boss_turret_squad
squad boss_ammo_spawn_owner_squad
static_array<squad, 3> boss_minion_squads
static_array<squad, 2> boss_wave_1_squads
static_array<squad, 3> boss_wave_2_squads
static_array<squad, 2> boss_wave_3_squads
squad boss_quest_squad
static_array<mission_microwave_polyp, 3> polyps
mission_microwave_polyp encounter_c_polyp
mission_microwave_squadwait cw_0
mission_microwave_squadwait cw_1
mission_microwave_squadwait cw_2
mission_microwave_squadwait cw_3
mission_microwave_squadwait cw_4
mission_microwave_squadwait cw_5
mission_microwave_squadwait cw_6
mission_microwave_squadwait cw_7
mission_microwave_squadwait cw_8
mission_microwave_squadwait cw_9
mission_microwave_squadwait cw_10
mission_microwave_squadwait cw_11
mission_microwave_squadwait cw_12
mission_microwave_squadwait cw_13
mission_microwave_squadwait cw_14
mission_microwave_squadwait cw_15
mission_microwave_squadwait cw_16
mission_microwave_squadwait cw_17
mission_microwave_squadwait cw_18
mission_microwave_squadwait cw_19
mission_microwave_squadwait cw_20
mission_microwave_squadwait cw_21
mission_microwave_squadwait cw_22
mission_microwave_squadwait cw_23
mission_microwave_squadwait cw_24
mission_microwave_squadwait cw_25
mission_microwave_squadwait cw_26
mission_microwave_squadwait cw_27

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_microwave_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == encounter_c_shadow_squad:
        cw_0.mark()
    if sq == encounter_c_centurion_squad:
        cw_1.mark()
    if sq == encounter_c_wizard_squads[0]:
        cw_2.mark()
    if sq == encounter_c_wizard_squads[1]:
        cw_3.mark()
    if sq == encounter_c_psion_squads[0]:
        cw_4.mark()
    if sq == encounter_c_psion_squads[1]:
        cw_5.mark()
    if sq == encounter_d_primary_squads[0]:
        cw_6.mark()
    if sq == encounter_d_primary_squads[1]:
        cw_7.mark()
    if sq == encounter_d_primary_squads[2]:
        cw_8.mark()
    if sq == encounter_d_primary_squads[3]:
        cw_9.mark()
    if sq == encounter_d_secondary_squads[0]:
        cw_10.mark()
    if sq == encounter_d_secondary_squads[1]:
        cw_11.mark()
    if sq == encounter_d_secondary_squads[2]:
        cw_12.mark()
    if sq == encounter_d_anchor_squads[0]:
        cw_13.mark()
    if sq == encounter_d_anchor_squads[1]:
        cw_14.mark()
    if sq == boss_wave_1_squads[0]:
        cw_15.mark()
    if sq == boss_wave_1_squads[1]:
        cw_16.mark()
    if sq == boss_wave_2_squads[0]:
        cw_17.mark()
    if sq == boss_wave_2_squads[1]:
        cw_18.mark()
    if sq == boss_wave_2_squads[2]:
        cw_19.mark()
    if sq == boss_quest_squad:
        cw_20.mark()
    if sq == boss_wave_3_squads[0]:
        cw_21.mark()
    if sq == boss_wave_3_squads[1]:
        cw_22.mark()
    if sq == boss_squad:
        cw_23.mark()
    if sq == boss_shadow_squad:
        cw_24.mark()
    if sq == boss_minion_squads[0]:
        cw_25.mark()
    if sq == boss_minion_squads[1]:
        cw_26.mark()
    if sq == boss_minion_squads[2]:
        cw_27.mark()
    pass

def squad_gone(sq):
    if sq == encounter_c_shadow_squad:
        return cw_0.gone(encounter_c_shadow_squad, "encounter_c_shadow_squad", false, "")
    if sq == encounter_c_centurion_squad:
        return cw_1.gone(encounter_c_centurion_squad, "encounter_c_centurion_squad", false, "")
    if sq == encounter_c_wizard_squads[0]:
        return cw_2.gone(encounter_c_wizard_squads[0], "encounter_c_wizard_squads[0]", false, "")
    if sq == encounter_c_wizard_squads[1]:
        return cw_3.gone(encounter_c_wizard_squads[1], "encounter_c_wizard_squads[1]", false, "")
    if sq == encounter_c_psion_squads[0]:
        return cw_4.gone(encounter_c_psion_squads[0], "encounter_c_psion_squads[0]", false, "")
    if sq == encounter_c_psion_squads[1]:
        return cw_5.gone(encounter_c_psion_squads[1], "encounter_c_psion_squads[1]", false, "")
    if sq == encounter_d_primary_squads[0]:
        return cw_6.gone(encounter_d_primary_squads[0], "encounter_d_primary_squads[0]", false, "")
    if sq == encounter_d_primary_squads[1]:
        return cw_7.gone(encounter_d_primary_squads[1], "encounter_d_primary_squads[1]", false, "")
    if sq == encounter_d_primary_squads[2]:
        return cw_8.gone(encounter_d_primary_squads[2], "encounter_d_primary_squads[2]", false, "")
    if sq == encounter_d_primary_squads[3]:
        return cw_9.gone(encounter_d_primary_squads[3], "encounter_d_primary_squads[3]", false, "")
    if sq == encounter_d_secondary_squads[0]:
        return cw_10.gone(encounter_d_secondary_squads[0], "encounter_d_secondary_squads[0]", false, "")
    if sq == encounter_d_secondary_squads[1]:
        return cw_11.gone(encounter_d_secondary_squads[1], "encounter_d_secondary_squads[1]", false, "")
    if sq == encounter_d_secondary_squads[2]:
        return cw_12.gone(encounter_d_secondary_squads[2], "encounter_d_secondary_squads[2]", false, "")
    if sq == encounter_d_anchor_squads[0]:
        return cw_13.gone(encounter_d_anchor_squads[0], "encounter_d_anchor_squads[0]", false, "")
    if sq == encounter_d_anchor_squads[1]:
        return cw_14.gone(encounter_d_anchor_squads[1], "encounter_d_anchor_squads[1]", false, "")
    if sq == boss_wave_1_squads[0]:
        return cw_15.gone(boss_wave_1_squads[0], "boss_wave_1_squads[0]", false, "")
    if sq == boss_wave_1_squads[1]:
        return cw_16.gone(boss_wave_1_squads[1], "boss_wave_1_squads[1]", false, "")
    if sq == boss_wave_2_squads[0]:
        return cw_17.gone(boss_wave_2_squads[0], "boss_wave_2_squads[0]", false, "")
    if sq == boss_wave_2_squads[1]:
        return cw_18.gone(boss_wave_2_squads[1], "boss_wave_2_squads[1]", false, "")
    if sq == boss_wave_2_squads[2]:
        return cw_19.gone(boss_wave_2_squads[2], "boss_wave_2_squads[2]", false, "")
    if sq == boss_quest_squad:
        return cw_20.gone(boss_quest_squad, "boss_quest_squad", true, "in the last fight of this world, before its end")
    if sq == boss_wave_3_squads[0]:
        return cw_21.gone(boss_wave_3_squads[0], "boss_wave_3_squads[0]", true, "in the last fight of this world, before its end")
    if sq == boss_wave_3_squads[1]:
        return cw_22.gone(boss_wave_3_squads[1], "boss_wave_3_squads[1]", true, "in the last fight of this world, before its end")
    if sq == boss_squad:
        return cw_23.gone(boss_squad, "boss_squad", true, "in the last fight of this world, before its end")
    if sq == boss_shadow_squad:
        return cw_24.gone(boss_shadow_squad, "boss_shadow_squad", true, "in the last fight of this world, before its end")
    if sq == boss_minion_squads[0]:
        return cw_25.gone(boss_minion_squads[0], "boss_minion_squads[0]", true, "in the last fight of this world, before its end")
    if sq == boss_minion_squads[1]:
        return cw_26.gone(boss_minion_squads[1], "boss_minion_squads[1]", true, "in the last fight of this world, before its end")
    if sq == boss_minion_squads[2]:
        return cw_27.gone(boss_minion_squads[2], "boss_minion_squads[2]", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(encounter_c_shadow_squad, "encounter_c_shadow_squad", false, "") or held
        held = cw_1.observe(encounter_c_centurion_squad, "encounter_c_centurion_squad", false, "") or held
        held = cw_2.observe(encounter_c_wizard_squads[0], "encounter_c_wizard_squads[0]", false, "") or held
        held = cw_3.observe(encounter_c_wizard_squads[1], "encounter_c_wizard_squads[1]", false, "") or held
        held = cw_4.observe(encounter_c_psion_squads[0], "encounter_c_psion_squads[0]", false, "") or held
        held = cw_5.observe(encounter_c_psion_squads[1], "encounter_c_psion_squads[1]", false, "") or held
        held = cw_6.observe(encounter_d_primary_squads[0], "encounter_d_primary_squads[0]", false, "") or held
        held = cw_7.observe(encounter_d_primary_squads[1], "encounter_d_primary_squads[1]", false, "") or held
        held = cw_8.observe(encounter_d_primary_squads[2], "encounter_d_primary_squads[2]", false, "") or held
        held = cw_9.observe(encounter_d_primary_squads[3], "encounter_d_primary_squads[3]", false, "") or held
        held = cw_10.observe(encounter_d_secondary_squads[0], "encounter_d_secondary_squads[0]", false, "") or held
        held = cw_11.observe(encounter_d_secondary_squads[1], "encounter_d_secondary_squads[1]", false, "") or held
        held = cw_12.observe(encounter_d_secondary_squads[2], "encounter_d_secondary_squads[2]", false, "") or held
        held = cw_13.observe(encounter_d_anchor_squads[0], "encounter_d_anchor_squads[0]", false, "") or held
        held = cw_14.observe(encounter_d_anchor_squads[1], "encounter_d_anchor_squads[1]", false, "") or held
        held = cw_15.observe(boss_wave_1_squads[0], "boss_wave_1_squads[0]", false, "") or held
        held = cw_16.observe(boss_wave_1_squads[1], "boss_wave_1_squads[1]", false, "") or held
        held = cw_17.observe(boss_wave_2_squads[0], "boss_wave_2_squads[0]", false, "") or held
        held = cw_18.observe(boss_wave_2_squads[1], "boss_wave_2_squads[1]", false, "") or held
        held = cw_19.observe(boss_wave_2_squads[2], "boss_wave_2_squads[2]", false, "") or held
        held = cw_20.observe(boss_quest_squad, "boss_quest_squad", true, "in the last fight of this world, before its end") or held
        held = cw_21.observe(boss_wave_3_squads[0], "boss_wave_3_squads[0]", true, "in the last fight of this world, before its end") or held
        held = cw_22.observe(boss_wave_3_squads[1], "boss_wave_3_squads[1]", true, "in the last fight of this world, before its end") or held
        held = cw_23.observe(boss_squad, "boss_squad", true, "in the last fight of this world, before its end") or held
        held = cw_24.observe(boss_shadow_squad, "boss_shadow_squad", true, "in the last fight of this world, before its end") or held
        held = cw_25.observe(boss_minion_squads[0], "boss_minion_squads[0]", true, "in the last fight of this world, before its end") or held
        held = cw_26.observe(boss_minion_squads[1], "boss_minion_squads[1]", true, "in the last fight of this world, before its end") or held
        held = cw_27.observe(boss_minion_squads[2], "boss_minion_squads[2]", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_microwave: no squad report from the game yet in this world: waits hold")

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

def begin_c():
    sc_c.wake()

script sc_c():
    taken_fx_object.create()
    encounter_c_trigger.reset()
    sleep_until(encounter_c_trigger.is_triggered())
    place_squads([encounter_c_shadow_squad, encounter_c_centurion_squad], [encounter_c_wizard_squads, encounter_c_psion_squads])
    sleep_until(squads_dead([encounter_c_shadow_squad, encounter_c_centurion_squad], [encounter_c_wizard_squads, encounter_c_psion_squads]))
    for p in polyps:
        p.raise()
    encounter_c_polyp.raise()
    sleep_until(polyps_dead())
    c_done = true

def polyps_dead():
    for p in polyps:
        if not p.dead():
            return false
    return encounter_c_polyp.dead()

def c_cleared():
    return c_done

def begin_d():
    sc_d.wake()

script sc_d():
    place_squads([encounter_d_spawn_owner_squad], [encounter_d_primary_squads])
    sleep_until(squads_dead([encounter_d_spawn_owner_squad], [encounter_d_primary_squads]))
    place_squads([], [encounter_d_secondary_squads])
    sleep_until(squads_dead([], [encounter_d_secondary_squads]))
    place_squads([], [encounter_d_anchor_squads])
    sleep_until(squads_dead([], [encounter_d_anchor_squads]))
    d_done = true

def d_cleared():
    return d_done

def begin_boss():
    sc_boss.wake()

script sc_boss():
    create_all(mine_objects)
    create_all(thermal_vent_objects)
    darkness_pool_high_object.create()
    darkness_pool_low_object.create()
    shade_spawner_object.create()
    place_squads([boss_squad, boss_shadow_squad, boss_turret_squad, boss_ammo_spawn_owner_squad], [boss_minion_squads])
    place_squads([], [boss_wave_1_squads])
    sleep_until(squads_dead([], [boss_wave_1_squads]))
    place_squads([], [boss_wave_2_squads])
    sleep_until(squads_dead([], [boss_wave_2_squads]))
    place_squads([boss_quest_squad], [boss_wave_3_squads])
    sleep_until(squads_dead([boss_quest_squad], [boss_wave_3_squads]))
    sleep_until(squads_dead([boss_squad, boss_shadow_squad], [boss_minion_squads]))
    boss_done = true

def boss_cleared():
    return boss_done
