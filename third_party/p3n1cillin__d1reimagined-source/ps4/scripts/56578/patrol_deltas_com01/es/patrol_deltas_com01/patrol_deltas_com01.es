# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_deltas_com01\patrol_deltas_com01.es
#
# Patrol the Cosmodrome (activity 93), on the patrol's own host. A public area's instance has the posts of
# the patrol beacons (ambient_cosmo); what a player uses is this world's: one terminal at each post, in a bundle
# of its own for each public area (the files beside this one), so a beacon is dead outside of a patrol.
# One phase that does not end: a patrol lasts until the player leaves it. Row: the names. Capture (one
# recorded patrol of build 51539): the answer about 2 s after the use, one objective record for each
# mission, its counter. One mission at a time: no beacon can be used while one runs. The voices are the row's own
# (cosmo_patrol_controller.patrol_audio). Ours: which terminal has which mission (but for 2 of them, see the
# README), their order, and the numbers. Written: kill, collect, VIP, race, Taken and scan missions and surveys, and the
# hidden one, which no beacon gives.

@activity_bundle(0x0ec11855)
@activity("patrol_deltas_com01")
@phase("patrol")

patrol_deltas_com01_patrol patrol
patrol_deltas_com01_controller cosmo_patrol_controller
patrol_deltas_com01_kill patrol_kill_enemy
patrol_deltas_com01_kill patrol_kill_enemy_1
patrol_deltas_com01_sighting patrol_sighting_array
patrol_deltas_com01_sighting patrol_sighting_delta_n
patrol_deltas_com01_sighting patrol_sighting_delta_s
patrol_deltas_com01_sighting patrol_sighting_dry_sea
patrol_deltas_com01_sighting patrol_sighting_graveyard
patrol_deltas_com01_sighting patrol_sighting_rocketyard
patrol_deltas_com01_loot patrol_loot_fallen_all_armor_a
patrol_deltas_com01_loot patrol_loot_fallen_all_armor_b
patrol_deltas_com01_loot patrol_loot_fallen_all_weapon
patrol_deltas_com01_loot patrol_loot_hive_all_armor_a
patrol_deltas_com01_loot patrol_loot_hive_all_armor_b
patrol_deltas_com01_vip patrol_kill_vip_shank
patrol_deltas_com01_vip patrol_kill_vip_vandal1
patrol_deltas_com01_vip patrol_kill_vip_dreg0
patrol_deltas_com01_vip patrol_kill_vip_vandal0
patrol_deltas_com01_vip patrol_kill_vip_servitor2
patrol_deltas_com01_vip patrol_kill_vip_knight
patrol_deltas_com01_vip patrol_kill_vip_servitor1
patrol_deltas_com01_vip patrol_kill_vip_wizard
patrol_deltas_com01_race_17 com_patrol_race_delta_n
patrol_deltas_com01_race_17 com_patrol_race_dry_sea
patrol_deltas_com01_taken_hunt com_patrol_taken_hunt_riksis
patrol_deltas_com01_unknown com_patrol_unknown
patrol_deltas_com01_scan patrol_scan_do_1
patrol_deltas_com01_scan patrol_scan_weap_1
patrol_deltas_com01_scan patrol_scan_nm
patrol_deltas_com01_scan patrol_scan_ship
patrol_deltas_com01_scan patrol_scan_nm_1
patrol_deltas_com01_scan patrol_scan_weap
patrol_deltas_com01_scan patrol_scan_ship_1
patrol_deltas_com01_scan patrol_scan_fwc
patrol_deltas_com01_scan patrol_scan_shader_1
encounter_handle bundle_383f80c7  # slice set 0
encounter_handle bundle_8335501a  # slice set 48
encounter_handle bundle_639c0b08  # slice set 56
encounter_handle bundle_574b044f  # slice set 88
encounter_handle bundle_be267cbf  # slice set 96
encounter_handle bundle_c2f6c08e  # slice set 160
encounter_handle bundle_0f3b7bff  # private: sq_patrol_vip_dreg, sq_patrol_vip_shank
encounter_handle bundle_5f241e51  # private: sq_patrol_vip_servitor1, sq_patrol_vip_vandal0
encounter_handle bundle_b9164045  # private: sq_patrol_vip_servitor2, sq_patrol_vip_vandal1
encounter_handle bundle_c7f6c067  # private: taken_hunt_hangar, taken_hunt_hangar_ultra_group
encounter_handle bundle_f2e1c076  # private: sq_patrol_vip_knight, sq_patrol_vip_wizard
bool busy = false  # a mission is taken: no beacon can be used until it is over
int wanted = 0  # which one, by its place in the list above; 0 once it runs
int finished = 0  # how many were done

@startup()
script ss_patrol_deltas_com01():
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.active)

# A member drops the mission (the game's own Abandon): it is over for the fireteam.
@startup()
script sc_dropped():
    int seen = 0
    while true:
        sleep_until(missions_dropped() != seen)
        seen = missions_dropped()
        com_patrol_unknown.drop()
        patrol_kill_enemy.drop()
        patrol_kill_enemy_1.drop()
        patrol_sighting_array.drop()
        patrol_sighting_delta_n.drop()
        patrol_sighting_delta_s.drop()
        patrol_sighting_dry_sea.drop()
        patrol_sighting_graveyard.drop()
        patrol_sighting_rocketyard.drop()
        patrol_loot_fallen_all_armor_a.drop()
        patrol_loot_fallen_all_armor_b.drop()
        patrol_loot_fallen_all_weapon.drop()
        patrol_loot_hive_all_armor_a.drop()
        patrol_loot_hive_all_armor_b.drop()
        patrol_kill_vip_shank.drop()
        patrol_kill_vip_vandal1.drop()
        patrol_kill_vip_dreg0.drop()
        patrol_kill_vip_vandal0.drop()
        patrol_kill_vip_servitor2.drop()
        patrol_kill_vip_knight.drop()
        patrol_kill_vip_servitor1.drop()
        patrol_kill_vip_wizard.drop()
        com_patrol_race_delta_n.drop()
        com_patrol_race_dry_sea.drop()
        com_patrol_taken_hunt_riksis.drop()
        patrol_scan_do_1.drop()
        patrol_scan_weap_1.drop()
        patrol_scan_nm.drop()
        patrol_scan_ship.drop()
        patrol_scan_nm_1.drop()
        patrol_scan_weap.drop()
        patrol_scan_ship_1.drop()
        patrol_scan_fwc.drop()
        patrol_scan_shader_1.drop()

@startup()
script sc_missions():
    int mission = 0
    int drops = 0
    while true:
        sleep_until(wanted != 0)
        if wanted < 25:
            cosmo_patrol_controller.patrol_audio.speak_to(user_class())
        if wanted == 25:
            cosmo_patrol_controller.patrol_audio.speak(4)
        if wanted == 26:
            cosmo_patrol_controller.patrol_audio.speak(9)
        if wanted == 27:
            cosmo_patrol_controller.patrol_audio.speak(6)
        if wanted == 28:
            cosmo_patrol_controller.patrol_audio.speak(8)
        if wanted == 29:
            cosmo_patrol_controller.patrol_audio.speak(6)
        if wanted == 30:
            cosmo_patrol_controller.patrol_audio.speak(9)
        if wanted == 31:
            cosmo_patrol_controller.patrol_audio.speak(8)
        if wanted == 32:
            cosmo_patrol_controller.patrol_audio.speak(5)
        if wanted == 33:
            cosmo_patrol_controller.patrol_audio.speak(7)
        sleep(2)  # capture: the host answered about 2 s after the use
        mission = wanted
        wanted = 0
        drops = missions_dropped()
        if mission == 1:
            patrol_kill_enemy.run()
        if mission == 2:
            patrol_kill_enemy_1.run()
        if mission == 3:
            patrol_sighting_array.run()
        if mission == 4:
            patrol_sighting_delta_n.run()
        if mission == 5:
            patrol_sighting_delta_s.run()
        if mission == 6:
            patrol_sighting_dry_sea.run()
        if mission == 7:
            patrol_sighting_graveyard.run()
        if mission == 8:
            patrol_sighting_rocketyard.run()
        if mission == 9:
            patrol_loot_fallen_all_armor_a.run()
        if mission == 10:
            patrol_loot_fallen_all_armor_b.run()
        if mission == 11:
            patrol_loot_fallen_all_weapon.run()
        if mission == 12:
            patrol_loot_hive_all_armor_a.run()
        if mission == 13:
            patrol_loot_hive_all_armor_b.run()
        if mission == 14:
            patrol_kill_vip_shank.run(bundle_0f3b7bff.sq_patrol_vip_shank)
        if mission == 15:
            patrol_kill_vip_vandal1.run(bundle_b9164045.sq_patrol_vip_vandal1)
        if mission == 16:
            patrol_kill_vip_dreg0.run(bundle_0f3b7bff.sq_patrol_vip_dreg)
        if mission == 17:
            patrol_kill_vip_vandal0.run(bundle_5f241e51.sq_patrol_vip_vandal0)
        if mission == 18:
            patrol_kill_vip_servitor2.run(bundle_b9164045.sq_patrol_vip_servitor2)
        if mission == 19:
            patrol_kill_vip_knight.run(bundle_f2e1c076.sq_patrol_vip_knight)
        if mission == 20:
            patrol_kill_vip_servitor1.run(bundle_5f241e51.sq_patrol_vip_servitor1)
        if mission == 21:
            patrol_kill_vip_wizard.run(bundle_f2e1c076.sq_patrol_vip_wizard)
        if mission == 22:
            com_patrol_race_delta_n.run()
        if mission == 23:
            com_patrol_race_dry_sea.run()
        if mission == 24:
            com_patrol_taken_hunt_riksis.run(bundle_c7f6c067.taken_hunt_hangar, bundle_c7f6c067.taken_hunt_hangar, 1, bundle_c7f6c067.taken_hunt_hangar_ultra_group)
        if mission == 25:
            patrol_scan_do_1.run()
        if mission == 26:
            patrol_scan_weap_1.run()
        if mission == 27:
            patrol_scan_nm.run()
        if mission == 28:
            patrol_scan_ship.run()
        if mission == 29:
            patrol_scan_nm_1.run()
        if mission == 30:
            patrol_scan_weap.run()
        if mission == 31:
            patrol_scan_ship_1.run()
        if mission == 32:
            patrol_scan_fwc.run()
        if mission == 33:
            patrol_scan_shader_1.run()
        busy = false
        if missions_dropped() == drops:
            finished = finished + 1

# The hidden mission: no beacon gives it, it starts by itself after another one. Capture (one): 18 seconds after. Ours: the chance,
# one in six after the first mission, two after the second and so on, so it comes with the sixth at the latest.
@startup()
script sc_hidden():
    int seen = 0
    int since = 0
    while true:
        sleep_until(finished != seen)
        seen = finished
        since = since + 1
        if random_range(1, 6) <= since:
            sleep(18)
            if not busy:
                busy = true
                since = 0
                cosmo_patrol_controller.patrol_audio.speak_to(user_class())
                com_patrol_unknown.run()
                busy = false

# Slice set 0: patrol_loot_fallen_all_weapon, then patrol_kill_vip_shank, then patrol_scan_do_1, then patrol_kill_enemy, then patrol_sighting_array, and again
@startup()
script sc_0_patrol_terminal():
    int turn = 0
    bundle_383f80c7.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_383f80c7.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 11  # patrol_loot_fallen_all_weapon
            if turn == 1:
                wanted = 14  # patrol_kill_vip_shank
            if turn == 2:
                wanted = 25  # patrol_scan_do_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 3  # patrol_sighting_array
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_383f80c7.patrol_terminal.disarm()
        if turn == 0:
            bundle_383f80c7.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_383f80c7.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_383f80c7.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_383f80c7.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_383f80c7.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_383f80c7.patrol_terminal.arm()

# Slice set 0: patrol_kill_vip_vandal1, then patrol_scan_weap_1, then patrol_kill_enemy, then patrol_sighting_array, then patrol_loot_hive_all_armor_a, and again
@startup()
script sc_0_patrol_terminal_1():
    int turn = 0
    bundle_383f80c7.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_383f80c7.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 15  # patrol_kill_vip_vandal1
            if turn == 1:
                wanted = 26  # patrol_scan_weap_1
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 3  # patrol_sighting_array
            if turn == 4:
                wanted = 12  # patrol_loot_hive_all_armor_a
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_383f80c7.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_383f80c7.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_383f80c7.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_383f80c7.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_383f80c7.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_383f80c7.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_383f80c7.patrol_terminal_1.arm()

# Slice set 48: com_patrol_race_delta_n, then patrol_loot_fallen_all_armor_a, then patrol_kill_vip_dreg0, then patrol_scan_nm, then patrol_kill_enemy, then patrol_sighting_delta_n, and again
@startup()
script sc_48_patrol_terminal():
    int turn = 0
    bundle_8335501a.patrol_terminal.mission_is(8)
    while true:
        sleep_until(bundle_8335501a.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 22  # com_patrol_race_delta_n
            if turn == 1:
                wanted = 9  # patrol_loot_fallen_all_armor_a
            if turn == 2:
                wanted = 16  # patrol_kill_vip_dreg0
            if turn == 3:
                wanted = 27  # patrol_scan_nm
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 4  # patrol_sighting_delta_n
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_8335501a.patrol_terminal.disarm()
        if turn == 0:
            bundle_8335501a.patrol_terminal.mission_is(8)
        if turn == 1:
            bundle_8335501a.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_8335501a.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_8335501a.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_8335501a.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_8335501a.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_8335501a.patrol_terminal.arm()

# Slice set 48: patrol_loot_fallen_all_weapon, then patrol_kill_vip_shank, then patrol_scan_nm, then patrol_kill_enemy, then patrol_sighting_delta_n, then com_patrol_race_delta_n, and again
@startup()
script sc_48_patrol_terminal_1():
    int turn = 0
    bundle_8335501a.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_8335501a.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 11  # patrol_loot_fallen_all_weapon
            if turn == 1:
                wanted = 14  # patrol_kill_vip_shank
            if turn == 2:
                wanted = 27  # patrol_scan_nm
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 4  # patrol_sighting_delta_n
            if turn == 5:
                wanted = 22  # com_patrol_race_delta_n
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_8335501a.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_8335501a.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_8335501a.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_8335501a.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_8335501a.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_8335501a.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_8335501a.patrol_terminal_1.mission_is(8)
        sleep_until(not busy)
        bundle_8335501a.patrol_terminal_1.arm()

# Slice set 48: patrol_kill_vip_dreg0, then patrol_scan_nm, then patrol_kill_enemy_1, then patrol_sighting_delta_n, then com_patrol_race_delta_n, then patrol_loot_fallen_all_armor_a, and again
@startup()
script sc_48_patrol_terminal_2():
    int turn = 0
    bundle_8335501a.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_8335501a.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 16  # patrol_kill_vip_dreg0
            if turn == 1:
                wanted = 27  # patrol_scan_nm
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 4  # patrol_sighting_delta_n
            if turn == 4:
                wanted = 22  # com_patrol_race_delta_n
            if turn == 5:
                wanted = 9  # patrol_loot_fallen_all_armor_a
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_8335501a.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_8335501a.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_8335501a.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_8335501a.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_8335501a.patrol_terminal_2.mission_is(6)
        if turn == 4:
            bundle_8335501a.patrol_terminal_2.mission_is(8)
        if turn == 5:
            bundle_8335501a.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_8335501a.patrol_terminal_2.arm()

# Slice set 56: com_patrol_taken_hunt_riksis, then patrol_loot_fallen_all_armor_b, then patrol_kill_vip_vandal0, then patrol_scan_ship, then patrol_kill_enemy, then patrol_sighting_graveyard, and again
@startup()
script sc_56_patrol_terminal():
    int turn = 0
    bundle_639c0b08.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_639c0b08.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 24  # com_patrol_taken_hunt_riksis
            if turn == 1:
                wanted = 10  # patrol_loot_fallen_all_armor_b
            if turn == 2:
                wanted = 17  # patrol_kill_vip_vandal0
            if turn == 3:
                wanted = 28  # patrol_scan_ship
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 7  # patrol_sighting_graveyard
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_639c0b08.patrol_terminal.disarm()
        if turn == 0:
            bundle_639c0b08.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_639c0b08.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_639c0b08.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_639c0b08.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_639c0b08.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_639c0b08.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_639c0b08.patrol_terminal.arm()

# Slice set 56: patrol_loot_fallen_all_weapon, then patrol_kill_vip_dreg0, then patrol_scan_nm_1, then patrol_kill_enemy, then patrol_sighting_delta_s, then com_patrol_taken_hunt_riksis, and again
@startup()
script sc_56_patrol_terminal_1():
    int turn = 0
    bundle_639c0b08.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_639c0b08.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 11  # patrol_loot_fallen_all_weapon
            if turn == 1:
                wanted = 16  # patrol_kill_vip_dreg0
            if turn == 2:
                wanted = 29  # patrol_scan_nm_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 5  # patrol_sighting_delta_s
            if turn == 5:
                wanted = 24  # com_patrol_taken_hunt_riksis
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_639c0b08.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_639c0b08.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_639c0b08.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_639c0b08.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_639c0b08.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_639c0b08.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_639c0b08.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_639c0b08.patrol_terminal_1.arm()

# Slice set 56: patrol_kill_vip_vandal0, then patrol_scan_ship, then patrol_kill_enemy_1, then patrol_sighting_delta_s, then com_patrol_taken_hunt_riksis, then patrol_loot_fallen_all_armor_b, and again
@startup()
script sc_56_patrol_terminal_2():
    int turn = 0
    bundle_639c0b08.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_639c0b08.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 17  # patrol_kill_vip_vandal0
            if turn == 1:
                wanted = 28  # patrol_scan_ship
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 5  # patrol_sighting_delta_s
            if turn == 4:
                wanted = 24  # com_patrol_taken_hunt_riksis
            if turn == 5:
                wanted = 10  # patrol_loot_fallen_all_armor_b
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_639c0b08.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_639c0b08.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_639c0b08.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_639c0b08.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_639c0b08.patrol_terminal_2.mission_is(6)
        if turn == 4:
            bundle_639c0b08.patrol_terminal_2.mission_is(10)
        if turn == 5:
            bundle_639c0b08.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_639c0b08.patrol_terminal_2.arm()

# Slice set 88: com_patrol_race_dry_sea, then patrol_loot_fallen_all_weapon, then patrol_kill_vip_servitor2, then patrol_scan_weap, then patrol_kill_enemy, then patrol_sighting_dry_sea, and again
@startup()
script sc_88_patrol_terminal():
    int turn = 0
    bundle_574b044f.patrol_terminal.mission_is(8)
    while true:
        sleep_until(bundle_574b044f.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 23  # com_patrol_race_dry_sea
            if turn == 1:
                wanted = 11  # patrol_loot_fallen_all_weapon
            if turn == 2:
                wanted = 18  # patrol_kill_vip_servitor2
            if turn == 3:
                wanted = 30  # patrol_scan_weap
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 6  # patrol_sighting_dry_sea
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_574b044f.patrol_terminal.disarm()
        if turn == 0:
            bundle_574b044f.patrol_terminal.mission_is(8)
        if turn == 1:
            bundle_574b044f.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_574b044f.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_574b044f.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_574b044f.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_574b044f.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_574b044f.patrol_terminal.arm()

# Slice set 88: patrol_loot_fallen_all_armor_a, then patrol_kill_vip_knight, then patrol_scan_ship_1, then patrol_kill_enemy, then patrol_sighting_dry_sea, then com_patrol_race_dry_sea, and again
@startup()
script sc_88_patrol_terminal_1():
    int turn = 0
    bundle_574b044f.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_574b044f.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 9  # patrol_loot_fallen_all_armor_a
            if turn == 1:
                wanted = 19  # patrol_kill_vip_knight
            if turn == 2:
                wanted = 31  # patrol_scan_ship_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 6  # patrol_sighting_dry_sea
            if turn == 5:
                wanted = 23  # com_patrol_race_dry_sea
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_574b044f.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_574b044f.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_574b044f.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_574b044f.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_574b044f.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_574b044f.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_574b044f.patrol_terminal_1.mission_is(8)
        sleep_until(not busy)
        bundle_574b044f.patrol_terminal_1.arm()

# Slice set 96: com_patrol_taken_hunt_riksis, then patrol_loot_fallen_all_armor_a, then patrol_kill_vip_servitor1, then patrol_scan_fwc, then patrol_kill_enemy, then patrol_sighting_rocketyard, and again
@startup()
script sc_96_patrol_terminal():
    int turn = 0
    bundle_be267cbf.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_be267cbf.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 24  # com_patrol_taken_hunt_riksis
            if turn == 1:
                wanted = 9  # patrol_loot_fallen_all_armor_a
            if turn == 2:
                wanted = 20  # patrol_kill_vip_servitor1
            if turn == 3:
                wanted = 32  # patrol_scan_fwc
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 8  # patrol_sighting_rocketyard
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_be267cbf.patrol_terminal.disarm()
        if turn == 0:
            bundle_be267cbf.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_be267cbf.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_be267cbf.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_be267cbf.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_be267cbf.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_be267cbf.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_be267cbf.patrol_terminal.arm()

# Slice set 96: patrol_loot_fallen_all_armor_b, then patrol_kill_vip_vandal0, then patrol_scan_fwc, then patrol_kill_enemy, then patrol_sighting_graveyard, then com_patrol_taken_hunt_riksis, and again
@startup()
script sc_96_patrol_terminal_1():
    int turn = 0
    bundle_be267cbf.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_be267cbf.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 10  # patrol_loot_fallen_all_armor_b
            if turn == 1:
                wanted = 17  # patrol_kill_vip_vandal0
            if turn == 2:
                wanted = 32  # patrol_scan_fwc
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 7  # patrol_sighting_graveyard
            if turn == 5:
                wanted = 24  # com_patrol_taken_hunt_riksis
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_be267cbf.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_be267cbf.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_be267cbf.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_be267cbf.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_be267cbf.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_be267cbf.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_be267cbf.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_be267cbf.patrol_terminal_1.arm()

# Slice set 160: patrol_loot_hive_all_armor_b, then patrol_kill_vip_knight, then patrol_scan_shader_1, then patrol_kill_enemy, then patrol_sighting_rocketyard, and again
@startup()
script sc_160_patrol_terminal():
    int turn = 0
    bundle_c2f6c08e.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_c2f6c08e.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 13  # patrol_loot_hive_all_armor_b
            if turn == 1:
                wanted = 19  # patrol_kill_vip_knight
            if turn == 2:
                wanted = 33  # patrol_scan_shader_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 8  # patrol_sighting_rocketyard
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_c2f6c08e.patrol_terminal.disarm()
        if turn == 0:
            bundle_c2f6c08e.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_c2f6c08e.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_c2f6c08e.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_c2f6c08e.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_c2f6c08e.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_c2f6c08e.patrol_terminal.arm()

# Slice set 160: patrol_kill_vip_wizard, then patrol_scan_shader_1, then patrol_kill_enemy, then patrol_sighting_rocketyard, then patrol_loot_fallen_all_weapon, and again
@startup()
script sc_160_patrol_terminal_1():
    int turn = 0
    bundle_c2f6c08e.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_c2f6c08e.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 21  # patrol_kill_vip_wizard
            if turn == 1:
                wanted = 33  # patrol_scan_shader_1
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 8  # patrol_sighting_rocketyard
            if turn == 4:
                wanted = 11  # patrol_loot_fallen_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_c2f6c08e.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_c2f6c08e.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_c2f6c08e.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_c2f6c08e.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_c2f6c08e.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_c2f6c08e.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_c2f6c08e.patrol_terminal_1.arm()

# Slice set 160: patrol_scan_shader_1, then patrol_kill_enemy_1, then patrol_sighting_rocketyard, then patrol_loot_hive_all_armor_b, then patrol_kill_vip_knight, and again
@startup()
script sc_160_patrol_terminal_2():
    int turn = 0
    bundle_c2f6c08e.patrol_terminal_2.mission_is(5)
    while true:
        sleep_until(bundle_c2f6c08e.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 33  # patrol_scan_shader_1
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 8  # patrol_sighting_rocketyard
            if turn == 3:
                wanted = 13  # patrol_loot_hive_all_armor_b
            if turn == 4:
                wanted = 19  # patrol_kill_vip_knight
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_c2f6c08e.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_c2f6c08e.patrol_terminal_2.mission_is(5)
        if turn == 1:
            bundle_c2f6c08e.patrol_terminal_2.mission_is(2)
        if turn == 2:
            bundle_c2f6c08e.patrol_terminal_2.mission_is(6)
        if turn == 3:
            bundle_c2f6c08e.patrol_terminal_2.mission_is(4)
        if turn == 4:
            bundle_c2f6c08e.patrol_terminal_2.mission_is(1)
        sleep_until(not busy)
        bundle_c2f6c08e.patrol_terminal_2.arm()
