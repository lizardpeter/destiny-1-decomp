# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_pandora\strike_pandora\enc_tower_pandora.es
#
# The tower: the encounter of tower_defeat_taken and tower_open_cell, in the bundle whose group
# id is 0x36befb56 (slice set 136, region tower; its name was not found, so the file name is
# ours). Hive fodder, shriekers, sentinels, the balconies, cutters, wizards and the terrace
# first; then the door guards, and after the door the stormers, the after-door squads and the
# sweepers. The Taken variants (names ending in _taken, and the blight prefabs' squads) are not
# placed. Authored from the row names; which squads answer which of the phases and their order
# are ours. Not written: the scanners' devices (scan_left, scan_right), the cutters' objects,
# the Taken mines, the blight and transmat prefabs, the door devices and the ammo crates.

@activity_bundle(0x36BEFB56)
bool taken_done = false
bool door_done = false
bool cleanup_done = false
squad sq_right_shrieker
squad sq_left_shrieker
squad sq_initial_fodder
squad sq_sentinel1
squad sq_sentinel2
squad sq_balcony1
squad sq_balcony2
squad sq_cutter
squad sq_cutter_1
squad sq_cutter_2
squad sq_cutter_3
squad sq_left
squad sq_right
squad sq_thrall1
squad sq_thrall2
squad sq_left_wizard
squad sq_right_wizard
squad sq_left_surge_wizard01
squad sq_left_surge_wizard02
squad sq_right_surge_wizard01
squad sq_right_surge_wizard02
squad sq_door_guardian
squad sq_door_enforcer
squad sq_door_bouncer
squad sq_door_shadow
squad sq_blight_left
squad sq_blight_right
squad sq_blight_left2
squad sq_blight_right2
squad sq_terrace_left
squad sq_terrace_right
squad sq_terrace_anchor
squad sq_lurkturret_left
squad sq_suppressturret_left
squad sq_lurkturret_right
squad sq_surpressturret_right
squad sq_suppress_left
squad sq_suppress_right
squad sq_stormers_weak
squad sq_stormers_strong
squad sq_after_door_fodder
squad sq_after_door_enforcer
squad sq_after_door_anchor
squad sq_after_door_turret
squad sq_sweeper1
squad sq_sweeper2
squad sq_sweeper3
trigger_volume tv_players_advanced
player_trigger pt_players_advanced bind(tv_players_advanced)
trigger_volume tv_back_platform
player_trigger pt_back_platform bind(tv_back_platform)
strike_pandora_squadwait cw_0
strike_pandora_squadwait cw_1
strike_pandora_squadwait cw_2
strike_pandora_squadwait cw_3
strike_pandora_squadwait cw_4
strike_pandora_squadwait cw_5
strike_pandora_squadwait cw_6
strike_pandora_squadwait cw_7
strike_pandora_squadwait cw_8
strike_pandora_squadwait cw_9
strike_pandora_squadwait cw_10
strike_pandora_squadwait cw_11
strike_pandora_squadwait cw_12
strike_pandora_squadwait cw_13
strike_pandora_squadwait cw_14
strike_pandora_squadwait cw_15
strike_pandora_squadwait cw_16
strike_pandora_squadwait cw_17
strike_pandora_squadwait cw_18
strike_pandora_squadwait cw_19
strike_pandora_squadwait cw_20
strike_pandora_squadwait cw_21
strike_pandora_squadwait cw_22
strike_pandora_squadwait cw_23
strike_pandora_squadwait cw_24
strike_pandora_squadwait cw_25
strike_pandora_squadwait cw_26
strike_pandora_squadwait cw_27
strike_pandora_squadwait cw_28
strike_pandora_squadwait cw_29
strike_pandora_squadwait cw_30
strike_pandora_squadwait cw_31
strike_pandora_squadwait cw_32
strike_pandora_squadwait cw_33
strike_pandora_squadwait cw_34
strike_pandora_squadwait cw_35
strike_pandora_squadwait cw_36
strike_pandora_squadwait cw_37
strike_pandora_squadwait cw_38
strike_pandora_squadwait cw_39
strike_pandora_squadwait cw_40
strike_pandora_squadwait cw_41
strike_pandora_squadwait cw_42
strike_pandora_squadwait cw_43
strike_pandora_squadwait cw_44
strike_pandora_squadwait cw_45
strike_pandora_squadwait cw_46

# The wait on a squad (ours, see strike_pandora_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_right_shrieker:
        cw_0.mark()
    if sq == sq_left_shrieker:
        cw_1.mark()
    if sq == sq_initial_fodder:
        cw_2.mark()
    if sq == sq_sentinel1:
        cw_3.mark()
    if sq == sq_sentinel2:
        cw_4.mark()
    if sq == sq_balcony1:
        cw_5.mark()
    if sq == sq_balcony2:
        cw_6.mark()
    if sq == sq_thrall1:
        cw_7.mark()
    if sq == sq_thrall2:
        cw_8.mark()
    if sq == sq_cutter:
        cw_9.mark()
    if sq == sq_cutter_1:
        cw_10.mark()
    if sq == sq_cutter_2:
        cw_11.mark()
    if sq == sq_cutter_3:
        cw_12.mark()
    if sq == sq_left:
        cw_13.mark()
    if sq == sq_right:
        cw_14.mark()
    if sq == sq_left_wizard:
        cw_15.mark()
    if sq == sq_right_wizard:
        cw_16.mark()
    if sq == sq_left_surge_wizard01:
        cw_17.mark()
    if sq == sq_left_surge_wizard02:
        cw_18.mark()
    if sq == sq_right_surge_wizard01:
        cw_19.mark()
    if sq == sq_right_surge_wizard02:
        cw_20.mark()
    if sq == sq_blight_left:
        cw_21.mark()
    if sq == sq_blight_right:
        cw_22.mark()
    if sq == sq_blight_left2:
        cw_23.mark()
    if sq == sq_blight_right2:
        cw_24.mark()
    if sq == sq_terrace_left:
        cw_25.mark()
    if sq == sq_terrace_right:
        cw_26.mark()
    if sq == sq_terrace_anchor:
        cw_27.mark()
    if sq == sq_lurkturret_left:
        cw_28.mark()
    if sq == sq_suppressturret_left:
        cw_29.mark()
    if sq == sq_lurkturret_right:
        cw_30.mark()
    if sq == sq_surpressturret_right:
        cw_31.mark()
    if sq == sq_suppress_left:
        cw_32.mark()
    if sq == sq_suppress_right:
        cw_33.mark()
    if sq == sq_door_guardian:
        cw_34.mark()
    if sq == sq_door_enforcer:
        cw_35.mark()
    if sq == sq_door_bouncer:
        cw_36.mark()
    if sq == sq_door_shadow:
        cw_37.mark()
    if sq == sq_stormers_weak:
        cw_38.mark()
    if sq == sq_stormers_strong:
        cw_39.mark()
    if sq == sq_after_door_fodder:
        cw_40.mark()
    if sq == sq_after_door_enforcer:
        cw_41.mark()
    if sq == sq_after_door_anchor:
        cw_42.mark()
    if sq == sq_after_door_turret:
        cw_43.mark()
    if sq == sq_sweeper1:
        cw_44.mark()
    if sq == sq_sweeper2:
        cw_45.mark()
    if sq == sq_sweeper3:
        cw_46.mark()
    pass

def squad_gone(sq):
    if sq == sq_right_shrieker:
        return cw_0.gone(sq_right_shrieker, "sq_right_shrieker", false, "")
    if sq == sq_left_shrieker:
        return cw_1.gone(sq_left_shrieker, "sq_left_shrieker", false, "")
    if sq == sq_initial_fodder:
        return cw_2.gone(sq_initial_fodder, "sq_initial_fodder", false, "")
    if sq == sq_sentinel1:
        return cw_3.gone(sq_sentinel1, "sq_sentinel1", false, "")
    if sq == sq_sentinel2:
        return cw_4.gone(sq_sentinel2, "sq_sentinel2", false, "")
    if sq == sq_balcony1:
        return cw_5.gone(sq_balcony1, "sq_balcony1", false, "")
    if sq == sq_balcony2:
        return cw_6.gone(sq_balcony2, "sq_balcony2", false, "")
    if sq == sq_thrall1:
        return cw_7.gone(sq_thrall1, "sq_thrall1", false, "")
    if sq == sq_thrall2:
        return cw_8.gone(sq_thrall2, "sq_thrall2", false, "")
    if sq == sq_cutter:
        return cw_9.skip("sq_cutter")
    if sq == sq_cutter_1:
        return cw_10.skip("sq_cutter_1")
    if sq == sq_cutter_2:
        return cw_11.skip("sq_cutter_2")
    if sq == sq_cutter_3:
        return cw_12.skip("sq_cutter_3")
    if sq == sq_left:
        return cw_13.gone(sq_left, "sq_left", false, "")
    if sq == sq_right:
        return cw_14.gone(sq_right, "sq_right", false, "")
    if sq == sq_left_wizard:
        return cw_15.gone(sq_left_wizard, "sq_left_wizard", false, "")
    if sq == sq_right_wizard:
        return cw_16.gone(sq_right_wizard, "sq_right_wizard", false, "")
    if sq == sq_left_surge_wizard01:
        return cw_17.gone(sq_left_surge_wizard01, "sq_left_surge_wizard01", false, "")
    if sq == sq_left_surge_wizard02:
        return cw_18.gone(sq_left_surge_wizard02, "sq_left_surge_wizard02", false, "")
    if sq == sq_right_surge_wizard01:
        return cw_19.gone(sq_right_surge_wizard01, "sq_right_surge_wizard01", false, "")
    if sq == sq_right_surge_wizard02:
        return cw_20.gone(sq_right_surge_wizard02, "sq_right_surge_wizard02", false, "")
    if sq == sq_blight_left:
        return cw_21.gone(sq_blight_left, "sq_blight_left", false, "")
    if sq == sq_blight_right:
        return cw_22.gone(sq_blight_right, "sq_blight_right", false, "")
    if sq == sq_blight_left2:
        return cw_23.gone(sq_blight_left2, "sq_blight_left2", false, "")
    if sq == sq_blight_right2:
        return cw_24.gone(sq_blight_right2, "sq_blight_right2", false, "")
    if sq == sq_terrace_left:
        return cw_25.gone(sq_terrace_left, "sq_terrace_left", false, "")
    if sq == sq_terrace_right:
        return cw_26.gone(sq_terrace_right, "sq_terrace_right", false, "")
    if sq == sq_terrace_anchor:
        return cw_27.gone(sq_terrace_anchor, "sq_terrace_anchor", false, "")
    if sq == sq_lurkturret_left:
        return cw_28.gone(sq_lurkturret_left, "sq_lurkturret_left", false, "")
    if sq == sq_suppressturret_left:
        return cw_29.gone(sq_suppressturret_left, "sq_suppressturret_left", false, "")
    if sq == sq_lurkturret_right:
        return cw_30.gone(sq_lurkturret_right, "sq_lurkturret_right", false, "")
    if sq == sq_surpressturret_right:
        return cw_31.gone(sq_surpressturret_right, "sq_surpressturret_right", false, "")
    if sq == sq_suppress_left:
        return cw_32.gone(sq_suppress_left, "sq_suppress_left", false, "")
    if sq == sq_suppress_right:
        return cw_33.gone(sq_suppress_right, "sq_suppress_right", false, "")
    if sq == sq_door_guardian:
        return cw_34.gone(sq_door_guardian, "sq_door_guardian", false, "")
    if sq == sq_door_enforcer:
        return cw_35.gone(sq_door_enforcer, "sq_door_enforcer", false, "")
    if sq == sq_door_bouncer:
        return cw_36.gone(sq_door_bouncer, "sq_door_bouncer", false, "")
    if sq == sq_door_shadow:
        return cw_37.gone(sq_door_shadow, "sq_door_shadow", false, "")
    if sq == sq_stormers_weak:
        return cw_38.gone(sq_stormers_weak, "sq_stormers_weak", false, "")
    if sq == sq_stormers_strong:
        return cw_39.gone(sq_stormers_strong, "sq_stormers_strong", false, "")
    if sq == sq_after_door_fodder:
        return cw_40.gone(sq_after_door_fodder, "sq_after_door_fodder", false, "")
    if sq == sq_after_door_enforcer:
        return cw_41.gone(sq_after_door_enforcer, "sq_after_door_enforcer", false, "")
    if sq == sq_after_door_anchor:
        return cw_42.gone(sq_after_door_anchor, "sq_after_door_anchor", false, "")
    if sq == sq_after_door_turret:
        return cw_43.gone(sq_after_door_turret, "sq_after_door_turret", false, "")
    if sq == sq_sweeper1:
        return cw_44.gone(sq_sweeper1, "sq_sweeper1", false, "")
    if sq == sq_sweeper2:
        return cw_45.gone(sq_sweeper2, "sq_sweeper2", false, "")
    if sq == sq_sweeper3:
        return cw_46.gone(sq_sweeper3, "sq_sweeper3", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_right_shrieker, "sq_right_shrieker", false, "") or held
        held = cw_1.observe(sq_left_shrieker, "sq_left_shrieker", false, "") or held
        held = cw_2.observe(sq_initial_fodder, "sq_initial_fodder", false, "") or held
        held = cw_3.observe(sq_sentinel1, "sq_sentinel1", false, "") or held
        held = cw_4.observe(sq_sentinel2, "sq_sentinel2", false, "") or held
        held = cw_5.observe(sq_balcony1, "sq_balcony1", false, "") or held
        held = cw_6.observe(sq_balcony2, "sq_balcony2", false, "") or held
        held = cw_7.observe(sq_thrall1, "sq_thrall1", false, "") or held
        held = cw_8.observe(sq_thrall2, "sq_thrall2", false, "") or held
        held = cw_13.observe(sq_left, "sq_left", false, "") or held
        held = cw_14.observe(sq_right, "sq_right", false, "") or held
        held = cw_15.observe(sq_left_wizard, "sq_left_wizard", false, "") or held
        held = cw_16.observe(sq_right_wizard, "sq_right_wizard", false, "") or held
        held = cw_17.observe(sq_left_surge_wizard01, "sq_left_surge_wizard01", false, "") or held
        held = cw_18.observe(sq_left_surge_wizard02, "sq_left_surge_wizard02", false, "") or held
        held = cw_19.observe(sq_right_surge_wizard01, "sq_right_surge_wizard01", false, "") or held
        held = cw_20.observe(sq_right_surge_wizard02, "sq_right_surge_wizard02", false, "") or held
        held = cw_21.observe(sq_blight_left, "sq_blight_left", false, "") or held
        held = cw_22.observe(sq_blight_right, "sq_blight_right", false, "") or held
        held = cw_23.observe(sq_blight_left2, "sq_blight_left2", false, "") or held
        held = cw_24.observe(sq_blight_right2, "sq_blight_right2", false, "") or held
        held = cw_25.observe(sq_terrace_left, "sq_terrace_left", false, "") or held
        held = cw_26.observe(sq_terrace_right, "sq_terrace_right", false, "") or held
        held = cw_27.observe(sq_terrace_anchor, "sq_terrace_anchor", false, "") or held
        held = cw_28.observe(sq_lurkturret_left, "sq_lurkturret_left", false, "") or held
        held = cw_29.observe(sq_suppressturret_left, "sq_suppressturret_left", false, "") or held
        held = cw_30.observe(sq_lurkturret_right, "sq_lurkturret_right", false, "") or held
        held = cw_31.observe(sq_surpressturret_right, "sq_surpressturret_right", false, "") or held
        held = cw_32.observe(sq_suppress_left, "sq_suppress_left", false, "") or held
        held = cw_33.observe(sq_suppress_right, "sq_suppress_right", false, "") or held
        held = cw_34.observe(sq_door_guardian, "sq_door_guardian", false, "") or held
        held = cw_35.observe(sq_door_enforcer, "sq_door_enforcer", false, "") or held
        held = cw_36.observe(sq_door_bouncer, "sq_door_bouncer", false, "") or held
        held = cw_37.observe(sq_door_shadow, "sq_door_shadow", false, "") or held
        held = cw_38.observe(sq_stormers_weak, "sq_stormers_weak", false, "") or held
        held = cw_39.observe(sq_stormers_strong, "sq_stormers_strong", false, "") or held
        held = cw_40.observe(sq_after_door_fodder, "sq_after_door_fodder", false, "") or held
        held = cw_41.observe(sq_after_door_enforcer, "sq_after_door_enforcer", false, "") or held
        held = cw_42.observe(sq_after_door_anchor, "sq_after_door_anchor", false, "") or held
        held = cw_43.observe(sq_after_door_turret, "sq_after_door_turret", false, "") or held
        held = cw_44.observe(sq_sweeper1, "sq_sweeper1", false, "") or held
        held = cw_45.observe(sq_sweeper2, "sq_sweeper2", false, "") or held
        held = cw_46.observe(sq_sweeper3, "sq_sweeper3", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_pandora: no squad report from the game yet in this world: waits hold")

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

def begin_taken():
    sc_taken.wake()

script sc_taken():
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_players_advanced.reset()
    fight([sq_right_shrieker, sq_left_shrieker, sq_initial_fodder, sq_sentinel1, sq_sentinel2])
    fight([sq_balcony1, sq_balcony2, sq_thrall1, sq_thrall2])
    sleep_until(pt_players_advanced.is_triggered())
    fight([sq_cutter, sq_cutter_1, sq_cutter_2, sq_cutter_3, sq_left, sq_right, sq_left_wizard, sq_right_wizard])
    fight([sq_left_surge_wizard01, sq_left_surge_wizard02, sq_right_surge_wizard01, sq_right_surge_wizard02])
    fight([sq_blight_left, sq_blight_right, sq_blight_left2, sq_blight_right2, sq_terrace_left, sq_terrace_right, sq_terrace_anchor, sq_lurkturret_left, sq_suppressturret_left, sq_lurkturret_right, sq_surpressturret_right, sq_suppress_left, sq_suppress_right])
    taken_done = true

def taken_cleared():
    return taken_done

def begin_door():
    sc_door.wake()

script sc_door():
    fight([sq_door_guardian, sq_door_enforcer, sq_door_bouncer, sq_door_shadow])
    door_done = true

def door_cleared():
    return door_done

def begin_cleanup():
    sc_cleanup.wake()

script sc_cleanup():
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_back_platform.reset()
    fight([sq_stormers_weak, sq_stormers_strong, sq_after_door_fodder, sq_after_door_enforcer, sq_after_door_anchor, sq_after_door_turret])
    sleep_until(pt_back_platform.is_triggered())
    fight([sq_sweeper1, sq_sweeper2, sq_sweeper3])
    cleanup_done = true

def cleanup_cleared():
    return cleanup_done
