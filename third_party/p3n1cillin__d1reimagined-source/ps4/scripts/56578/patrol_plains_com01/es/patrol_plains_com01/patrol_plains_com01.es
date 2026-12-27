# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_plains_com01\patrol_plains_com01.es
#
# Patrol Mars (activity 95, and its older copy 11), on the patrol's own host. A public area's instance has the posts of
# the patrol beacons (ambient_mars); what a player uses is this world's: one terminal at each post, in a bundle
# of its own for each public area (the files beside this one), so a beacon is dead outside of a patrol.
# One phase that does not end: a patrol lasts until the player leaves it. Row: the names. Capture (one
# recorded patrol of build 51539): the answer about 2 s after the use, one objective record for each
# mission, its counter. One mission at a time: no beacon can be used while one runs. The voices are the row's own
# (mars_patrol_controller.patrol_audio). Ours: which terminal has which mission (but for 0 of them, see the
# README), their order, and the numbers. Written: kill, collect, VIP, race, Taken and scan missions and surveys, and the
# hidden one, which no beacon gives.

@activity_bundle(0xed129a7d)
@activity("patrol_plains_com01")
@phase("patrol")

patrol_plains_com01_patrol patrol
patrol_plains_com01_controller mars_patrol_controller
patrol_plains_com01_kill patrol_kill_enemy
patrol_plains_com01_kill patrol_kill_enemy_1
patrol_plains_com01_sighting patrol_sighting_valley
patrol_plains_com01_loot patrol_loot_cabal_all_armor_a
patrol_plains_com01_loot patrol_loot_vex_all_armor_a
patrol_plains_com01_loot patrol_loot_cabal_all_weapon
patrol_plains_com01_loot patrol_loot_vex_all_weapon
patrol_plains_com01_vip patrol_kill_vip_legionary_chkpt
patrol_plains_com01_vip patrol_kill_vip_phalanx_chkpt
patrol_plains_com01_vip patrol_kill_vip_centurion_atrium
patrol_plains_com01_vip patrol_kill_vip_phalanx_atrium
patrol_plains_com01_vip patrol_kill_vip_centurion_gatehs
patrol_plains_com01_vip patrol_kill_vip_centurion_rubi
patrol_plains_com01_vip patrol_kill_vip_legionary_rubi
patrol_plains_com01_vip patrol_kill_vip_minotaur_lobby
patrol_plains_com01_vip patrol_kill_vip_harpy_lobby
patrol_plains_com01_race_17 com_patrol_race_battleground
patrol_plains_com01_race_18 com_patrol_race_plains
patrol_plains_com01_taken_hunt com_patrol_taken_hunt_primus
patrol_plains_com01_unknown com_patrol_unknown
patrol_plains_com01_scan patrol_scan_ship_1
patrol_plains_com01_scan patrol_scan_shader_1
patrol_plains_com01_scan patrol_scan_nm
patrol_plains_com01_scan patrol_scan_weap_1
patrol_plains_com01_scan patrol_scan_fwc_1
patrol_plains_com01_scan patrol_scan_do_1
patrol_plains_com01_scan patrol_scan_crypt
patrol_plains_com01_scan patrol_scan_weap
patrol_plains_com01_scan patrol_scan_ship
patrol_plains_com01_scan patrol_scan_do
patrol_plains_com01_scan patrol_scan_shader
patrol_plains_com01_scan patrol_scan_fwc
patrol_plains_com01_scan patrol_scan_crypt_1
encounter_handle bundle_e42e8831  # slice set 8
encounter_handle bundle_bda548b6  # slice set 48
encounter_handle bundle_56f0316c  # slice set 112
encounter_handle bundle_a90c6219  # slice set 144
encounter_handle bundle_2a7cea39  # slice set 192
encounter_handle bundle_92f02063  # slice set 208
encounter_handle bundle_136c0cdc  # private: sq_patrol_vip_centurion_rubicon, sq_patrol_vip_legionary_rubicon
encounter_handle bundle_3ab1a007  # private: sq_patrol_vip_centurion_gatehs, taken_hunt_gatehouse
encounter_handle bundle_4c59eac1  # private: taken_hunt_warbase, taken_hunt_warbase_ultra_group
encounter_handle bundle_b9bebe9c  # private: sq_patrol_vip_harpy_lobby, sq_patrol_vip_minotaur_lobby
encounter_handle bundle_bb4d829c  # private: sq_patrol_vip_legionary_chkpt, sq_patrol_vip_phalanx_chkpt
encounter_handle bundle_c15d178c  # private: sq_patrol_vip_centurion_atr, sq_patrol_vip_phalanx_atrium
bool busy = false  # a mission is taken: no beacon can be used until it is over
int wanted = 0  # which one, by its place in the list above; 0 once it runs
int finished = 0  # how many were done

@startup()
script ss_patrol_plains_com01():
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
        patrol_sighting_valley.drop()
        patrol_loot_cabal_all_armor_a.drop()
        patrol_loot_vex_all_armor_a.drop()
        patrol_loot_cabal_all_weapon.drop()
        patrol_loot_vex_all_weapon.drop()
        patrol_kill_vip_legionary_chkpt.drop()
        patrol_kill_vip_phalanx_chkpt.drop()
        patrol_kill_vip_centurion_atrium.drop()
        patrol_kill_vip_phalanx_atrium.drop()
        patrol_kill_vip_centurion_gatehs.drop()
        patrol_kill_vip_centurion_rubi.drop()
        patrol_kill_vip_legionary_rubi.drop()
        patrol_kill_vip_minotaur_lobby.drop()
        patrol_kill_vip_harpy_lobby.drop()
        com_patrol_race_battleground.drop()
        com_patrol_race_plains.drop()
        com_patrol_taken_hunt_primus.drop()
        patrol_scan_ship_1.drop()
        patrol_scan_shader_1.drop()
        patrol_scan_nm.drop()
        patrol_scan_weap_1.drop()
        patrol_scan_fwc_1.drop()
        patrol_scan_do_1.drop()
        patrol_scan_crypt.drop()
        patrol_scan_weap.drop()
        patrol_scan_ship.drop()
        patrol_scan_do.drop()
        patrol_scan_shader.drop()
        patrol_scan_fwc.drop()
        patrol_scan_crypt_1.drop()

@startup()
script sc_missions():
    int mission = 0
    int drops = 0
    while true:
        sleep_until(wanted != 0)
        if wanted < 20:
            mars_patrol_controller.patrol_audio.speak_to(user_class())
        if wanted == 20:
            mars_patrol_controller.patrol_audio.speak(8)
        if wanted == 21:
            mars_patrol_controller.patrol_audio.speak(7)
        if wanted == 22:
            mars_patrol_controller.patrol_audio.speak(6)
        if wanted == 23:
            mars_patrol_controller.patrol_audio.speak(9)
        if wanted == 24:
            mars_patrol_controller.patrol_audio.speak(5)
        if wanted == 25:
            mars_patrol_controller.patrol_audio.speak(4)
        if wanted == 26:
            mars_patrol_controller.patrol_audio.speak(3)
        if wanted == 27:
            mars_patrol_controller.patrol_audio.speak(9)
        if wanted == 28:
            mars_patrol_controller.patrol_audio.speak(8)
        if wanted == 29:
            mars_patrol_controller.patrol_audio.speak(4)
        if wanted == 30:
            mars_patrol_controller.patrol_audio.speak(7)
        if wanted == 31:
            mars_patrol_controller.patrol_audio.speak(5)
        if wanted == 32:
            mars_patrol_controller.patrol_audio.speak(3)
        sleep(2)  # capture: the host answered about 2 s after the use
        mission = wanted
        wanted = 0
        drops = missions_dropped()
        if mission == 1:
            patrol_kill_enemy.run()
        if mission == 2:
            patrol_kill_enemy_1.run()
        if mission == 3:
            patrol_sighting_valley.run()
        if mission == 4:
            patrol_loot_cabal_all_armor_a.run()
        if mission == 5:
            patrol_loot_vex_all_armor_a.run()
        if mission == 6:
            patrol_loot_cabal_all_weapon.run()
        if mission == 7:
            patrol_loot_vex_all_weapon.run()
        if mission == 8:
            patrol_kill_vip_legionary_chkpt.run(bundle_bb4d829c.sq_patrol_vip_legionary_chkpt)
        if mission == 9:
            patrol_kill_vip_phalanx_chkpt.run(bundle_bb4d829c.sq_patrol_vip_phalanx_chkpt)
        if mission == 10:
            patrol_kill_vip_centurion_atrium.run(bundle_c15d178c.sq_patrol_vip_centurion_atr)
        if mission == 11:
            patrol_kill_vip_phalanx_atrium.run(bundle_c15d178c.sq_patrol_vip_phalanx_atrium)
        if mission == 12:
            patrol_kill_vip_centurion_gatehs.run(bundle_3ab1a007.sq_patrol_vip_centurion_gatehs)
        if mission == 13:
            patrol_kill_vip_centurion_rubi.run(bundle_136c0cdc.sq_patrol_vip_centurion_rubicon)
        if mission == 14:
            patrol_kill_vip_legionary_rubi.run(bundle_136c0cdc.sq_patrol_vip_legionary_rubicon)
        if mission == 15:
            patrol_kill_vip_minotaur_lobby.run(bundle_b9bebe9c.sq_patrol_vip_minotaur_lobby)
        if mission == 16:
            patrol_kill_vip_harpy_lobby.run(bundle_b9bebe9c.sq_patrol_vip_harpy_lobby)
        if mission == 17:
            com_patrol_race_battleground.run()
        if mission == 18:
            com_patrol_race_plains.run()
        if mission == 19:
            com_patrol_taken_hunt_primus.run(bundle_3ab1a007.taken_hunt_gatehouse, bundle_4c59eac1.taken_hunt_warbase, 2, bundle_4c59eac1.taken_hunt_warbase_ultra_group)
        if mission == 20:
            patrol_scan_ship_1.run()
        if mission == 21:
            patrol_scan_shader_1.run()
        if mission == 22:
            patrol_scan_nm.run()
        if mission == 23:
            patrol_scan_weap_1.run()
        if mission == 24:
            patrol_scan_fwc_1.run()
        if mission == 25:
            patrol_scan_do_1.run()
        if mission == 26:
            patrol_scan_crypt.run()
        if mission == 27:
            patrol_scan_weap.run()
        if mission == 28:
            patrol_scan_ship.run()
        if mission == 29:
            patrol_scan_do.run()
        if mission == 30:
            patrol_scan_shader.run()
        if mission == 31:
            patrol_scan_fwc.run()
        if mission == 32:
            patrol_scan_crypt_1.run()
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
                mars_patrol_controller.patrol_audio.speak_to(user_class())
                com_patrol_unknown.run()
                busy = false

# Slice set 8: com_patrol_taken_hunt_primus, then com_patrol_race_battleground, then patrol_loot_cabal_all_armor_a, then patrol_kill_vip_legionary_chkpt, then patrol_scan_ship_1, then patrol_kill_enemy, and again
@startup()
script sc_8_patrol_terminal():
    int turn = 0
    bundle_e42e8831.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_e42e8831.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 19  # com_patrol_taken_hunt_primus
            if turn == 1:
                wanted = 17  # com_patrol_race_battleground
            if turn == 2:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            if turn == 3:
                wanted = 8  # patrol_kill_vip_legionary_chkpt
            if turn == 4:
                wanted = 20  # patrol_scan_ship_1
            if turn == 5:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_e42e8831.patrol_terminal.disarm()
        if turn == 0:
            bundle_e42e8831.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_e42e8831.patrol_terminal.mission_is(8)
        if turn == 2:
            bundle_e42e8831.patrol_terminal.mission_is(4)
        if turn == 3:
            bundle_e42e8831.patrol_terminal.mission_is(1)
        if turn == 4:
            bundle_e42e8831.patrol_terminal.mission_is(5)
        if turn == 5:
            bundle_e42e8831.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_e42e8831.patrol_terminal.arm()

# Slice set 8: com_patrol_race_battleground, then patrol_loot_vex_all_armor_a, then patrol_kill_vip_phalanx_chkpt, then patrol_scan_shader_1, then patrol_kill_enemy, then com_patrol_taken_hunt_primus, and again
@startup()
script sc_8_patrol_terminal_1():
    int turn = 0
    bundle_e42e8831.patrol_terminal_1.mission_is(8)
    while true:
        sleep_until(bundle_e42e8831.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 17  # com_patrol_race_battleground
            if turn == 1:
                wanted = 5  # patrol_loot_vex_all_armor_a
            if turn == 2:
                wanted = 9  # patrol_kill_vip_phalanx_chkpt
            if turn == 3:
                wanted = 21  # patrol_scan_shader_1
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 19  # com_patrol_taken_hunt_primus
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_e42e8831.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_e42e8831.patrol_terminal_1.mission_is(8)
        if turn == 1:
            bundle_e42e8831.patrol_terminal_1.mission_is(4)
        if turn == 2:
            bundle_e42e8831.patrol_terminal_1.mission_is(1)
        if turn == 3:
            bundle_e42e8831.patrol_terminal_1.mission_is(5)
        if turn == 4:
            bundle_e42e8831.patrol_terminal_1.mission_is(2)
        if turn == 5:
            bundle_e42e8831.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_e42e8831.patrol_terminal_1.arm()

# Slice set 8: patrol_loot_cabal_all_armor_a, then patrol_kill_vip_legionary_chkpt, then patrol_scan_ship_1, then patrol_kill_enemy_1, then com_patrol_taken_hunt_primus, then com_patrol_race_battleground, and again
@startup()
script sc_8_patrol_terminal_2():
    int turn = 0
    bundle_e42e8831.patrol_terminal_2.mission_is(4)
    while true:
        sleep_until(bundle_e42e8831.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            if turn == 1:
                wanted = 8  # patrol_kill_vip_legionary_chkpt
            if turn == 2:
                wanted = 20  # patrol_scan_ship_1
            if turn == 3:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 4:
                wanted = 19  # com_patrol_taken_hunt_primus
            if turn == 5:
                wanted = 17  # com_patrol_race_battleground
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_e42e8831.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_e42e8831.patrol_terminal_2.mission_is(4)
        if turn == 1:
            bundle_e42e8831.patrol_terminal_2.mission_is(1)
        if turn == 2:
            bundle_e42e8831.patrol_terminal_2.mission_is(5)
        if turn == 3:
            bundle_e42e8831.patrol_terminal_2.mission_is(2)
        if turn == 4:
            bundle_e42e8831.patrol_terminal_2.mission_is(10)
        if turn == 5:
            bundle_e42e8831.patrol_terminal_2.mission_is(8)
        sleep_until(not busy)
        bundle_e42e8831.patrol_terminal_2.arm()

# Slice set 48: patrol_loot_cabal_all_weapon, then patrol_kill_vip_centurion_atrium, then patrol_scan_nm, then patrol_kill_enemy, and again
@startup()
script sc_48_patrol_terminal():
    int turn = 0
    bundle_bda548b6.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_bda548b6.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 6  # patrol_loot_cabal_all_weapon
            if turn == 1:
                wanted = 10  # patrol_kill_vip_centurion_atrium
            if turn == 2:
                wanted = 22  # patrol_scan_nm
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 4:
                turn = 0
        bundle_bda548b6.patrol_terminal.disarm()
        if turn == 0:
            bundle_bda548b6.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_bda548b6.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_bda548b6.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_bda548b6.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_bda548b6.patrol_terminal.arm()

# Slice set 48: patrol_kill_vip_phalanx_atrium, then patrol_scan_weap_1, then patrol_kill_enemy, then patrol_loot_cabal_all_armor_a, and again
@startup()
script sc_48_patrol_terminal_1():
    int turn = 0
    bundle_bda548b6.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_bda548b6.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 11  # patrol_kill_vip_phalanx_atrium
            if turn == 1:
                wanted = 23  # patrol_scan_weap_1
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            turn = turn + 1
            if turn == 4:
                turn = 0
        bundle_bda548b6.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_bda548b6.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_bda548b6.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_bda548b6.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_bda548b6.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_bda548b6.patrol_terminal_1.arm()

# Slice set 112: com_patrol_taken_hunt_primus, then patrol_loot_cabal_all_armor_a, then patrol_kill_vip_centurion_gatehs, then patrol_scan_fwc_1, then patrol_kill_enemy, and again
@startup()
script sc_112_patrol_terminal():
    int turn = 0
    bundle_56f0316c.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_56f0316c.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 19  # com_patrol_taken_hunt_primus
            if turn == 1:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            if turn == 2:
                wanted = 12  # patrol_kill_vip_centurion_gatehs
            if turn == 3:
                wanted = 24  # patrol_scan_fwc_1
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_56f0316c.patrol_terminal.disarm()
        if turn == 0:
            bundle_56f0316c.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_56f0316c.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_56f0316c.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_56f0316c.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_56f0316c.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_56f0316c.patrol_terminal.arm()

# Slice set 112: patrol_loot_cabal_all_weapon, then patrol_kill_vip_centurion_rubi, then patrol_scan_do_1, then patrol_kill_enemy, then com_patrol_taken_hunt_primus, and again
@startup()
script sc_112_patrol_terminal_1():
    int turn = 0
    bundle_56f0316c.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_56f0316c.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 6  # patrol_loot_cabal_all_weapon
            if turn == 1:
                wanted = 13  # patrol_kill_vip_centurion_rubi
            if turn == 2:
                wanted = 25  # patrol_scan_do_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 19  # com_patrol_taken_hunt_primus
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_56f0316c.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_56f0316c.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_56f0316c.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_56f0316c.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_56f0316c.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_56f0316c.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_56f0316c.patrol_terminal_1.arm()

# Slice set 144: com_patrol_race_plains, then patrol_loot_cabal_all_weapon, then patrol_kill_vip_legionary_rubi, then patrol_scan_crypt, then patrol_kill_enemy, and again
@startup()
script sc_144_patrol_terminal():
    int turn = 0
    bundle_a90c6219.patrol_terminal.mission_is(8)
    while true:
        sleep_until(bundle_a90c6219.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 18  # com_patrol_race_plains
            if turn == 1:
                wanted = 6  # patrol_loot_cabal_all_weapon
            if turn == 2:
                wanted = 14  # patrol_kill_vip_legionary_rubi
            if turn == 3:
                wanted = 26  # patrol_scan_crypt
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_a90c6219.patrol_terminal.disarm()
        if turn == 0:
            bundle_a90c6219.patrol_terminal.mission_is(8)
        if turn == 1:
            bundle_a90c6219.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_a90c6219.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_a90c6219.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_a90c6219.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_a90c6219.patrol_terminal.arm()

# Slice set 144: patrol_loot_vex_all_weapon, then patrol_kill_vip_centurion_rubi, then patrol_scan_weap, then patrol_kill_enemy, then com_patrol_race_plains, and again
@startup()
script sc_144_patrol_terminal_1():
    int turn = 0
    bundle_a90c6219.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_a90c6219.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 7  # patrol_loot_vex_all_weapon
            if turn == 1:
                wanted = 13  # patrol_kill_vip_centurion_rubi
            if turn == 2:
                wanted = 27  # patrol_scan_weap
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 18  # com_patrol_race_plains
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_a90c6219.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_a90c6219.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_a90c6219.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_a90c6219.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_a90c6219.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_a90c6219.patrol_terminal_1.mission_is(8)
        sleep_until(not busy)
        bundle_a90c6219.patrol_terminal_1.arm()

# Slice set 144: patrol_kill_vip_legionary_rubi, then patrol_scan_crypt, then patrol_kill_enemy_1, then com_patrol_race_plains, then patrol_loot_cabal_all_weapon, and again
@startup()
script sc_144_patrol_terminal_2():
    int turn = 0
    bundle_a90c6219.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_a90c6219.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 14  # patrol_kill_vip_legionary_rubi
            if turn == 1:
                wanted = 26  # patrol_scan_crypt
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 18  # com_patrol_race_plains
            if turn == 4:
                wanted = 6  # patrol_loot_cabal_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_a90c6219.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_a90c6219.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_a90c6219.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_a90c6219.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_a90c6219.patrol_terminal_2.mission_is(8)
        if turn == 4:
            bundle_a90c6219.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_a90c6219.patrol_terminal_2.arm()

# Slice set 192: patrol_loot_vex_all_armor_a, then patrol_kill_vip_minotaur_lobby, then patrol_scan_ship, then patrol_kill_enemy, and again
@startup()
script sc_192_patrol_terminal():
    int turn = 0
    bundle_2a7cea39.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_2a7cea39.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 5  # patrol_loot_vex_all_armor_a
            if turn == 1:
                wanted = 15  # patrol_kill_vip_minotaur_lobby
            if turn == 2:
                wanted = 28  # patrol_scan_ship
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 4:
                turn = 0
        bundle_2a7cea39.patrol_terminal.disarm()
        if turn == 0:
            bundle_2a7cea39.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_2a7cea39.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_2a7cea39.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_2a7cea39.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_2a7cea39.patrol_terminal.arm()

# Slice set 192: patrol_kill_vip_harpy_lobby, then patrol_scan_do, then patrol_kill_enemy, then patrol_loot_cabal_all_armor_a, and again
@startup()
script sc_192_patrol_terminal_1():
    int turn = 0
    bundle_2a7cea39.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_2a7cea39.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 16  # patrol_kill_vip_harpy_lobby
            if turn == 1:
                wanted = 29  # patrol_scan_do
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            turn = turn + 1
            if turn == 4:
                turn = 0
        bundle_2a7cea39.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_2a7cea39.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_2a7cea39.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_2a7cea39.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_2a7cea39.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_2a7cea39.patrol_terminal_1.arm()

# Slice set 192: patrol_scan_shader, then patrol_kill_enemy_1, then patrol_loot_vex_all_armor_a, then patrol_kill_vip_minotaur_lobby, and again
@startup()
script sc_192_patrol_terminal_2():
    int turn = 0
    bundle_2a7cea39.patrol_terminal_2.mission_is(5)
    while true:
        sleep_until(bundle_2a7cea39.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 30  # patrol_scan_shader
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 5  # patrol_loot_vex_all_armor_a
            if turn == 3:
                wanted = 15  # patrol_kill_vip_minotaur_lobby
            turn = turn + 1
            if turn == 4:
                turn = 0
        bundle_2a7cea39.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_2a7cea39.patrol_terminal_2.mission_is(5)
        if turn == 1:
            bundle_2a7cea39.patrol_terminal_2.mission_is(2)
        if turn == 2:
            bundle_2a7cea39.patrol_terminal_2.mission_is(4)
        if turn == 3:
            bundle_2a7cea39.patrol_terminal_2.mission_is(1)
        sleep_until(not busy)
        bundle_2a7cea39.patrol_terminal_2.arm()

# Slice set 208: patrol_loot_cabal_all_armor_a, then patrol_kill_vip_phalanx_chkpt, then patrol_scan_fwc, then patrol_kill_enemy, then patrol_sighting_valley, and again
@startup()
script sc_208_patrol_terminal():
    int turn = 0
    bundle_92f02063.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_92f02063.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            if turn == 1:
                wanted = 9  # patrol_kill_vip_phalanx_chkpt
            if turn == 2:
                wanted = 31  # patrol_scan_fwc
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 3  # patrol_sighting_valley
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_92f02063.patrol_terminal.disarm()
        if turn == 0:
            bundle_92f02063.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_92f02063.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_92f02063.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_92f02063.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_92f02063.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_92f02063.patrol_terminal.arm()

# Slice set 208: patrol_kill_vip_legionary_chkpt, then patrol_scan_crypt_1, then patrol_kill_enemy, then patrol_sighting_valley, then patrol_loot_vex_all_weapon, and again
@startup()
script sc_208_patrol_terminal_1():
    int turn = 0
    bundle_92f02063.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_92f02063.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 8  # patrol_kill_vip_legionary_chkpt
            if turn == 1:
                wanted = 32  # patrol_scan_crypt_1
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 3  # patrol_sighting_valley
            if turn == 4:
                wanted = 7  # patrol_loot_vex_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_92f02063.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_92f02063.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_92f02063.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_92f02063.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_92f02063.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_92f02063.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_92f02063.patrol_terminal_1.arm()

# Slice set 208: patrol_scan_fwc, then patrol_kill_enemy_1, then patrol_sighting_valley, then patrol_loot_cabal_all_armor_a, then patrol_kill_vip_phalanx_chkpt, and again
@startup()
script sc_208_patrol_terminal_2():
    int turn = 0
    bundle_92f02063.patrol_terminal_2.mission_is(5)
    while true:
        sleep_until(bundle_92f02063.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 31  # patrol_scan_fwc
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 3  # patrol_sighting_valley
            if turn == 3:
                wanted = 4  # patrol_loot_cabal_all_armor_a
            if turn == 4:
                wanted = 9  # patrol_kill_vip_phalanx_chkpt
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_92f02063.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_92f02063.patrol_terminal_2.mission_is(5)
        if turn == 1:
            bundle_92f02063.patrol_terminal_2.mission_is(2)
        if turn == 2:
            bundle_92f02063.patrol_terminal_2.mission_is(6)
        if turn == 3:
            bundle_92f02063.patrol_terminal_2.mission_is(4)
        if turn == 4:
            bundle_92f02063.patrol_terminal_2.mission_is(1)
        sleep_until(not busy)
        bundle_92f02063.patrol_terminal_2.arm()
