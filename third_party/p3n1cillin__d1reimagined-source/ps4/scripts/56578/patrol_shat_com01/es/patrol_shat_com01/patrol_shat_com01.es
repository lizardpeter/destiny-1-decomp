# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_shat_com01\patrol_shat_com01.es
#
# Patrol Venus (activity 97, and its older copy 10), on the patrol's own host. A public area's instance has the posts of
# the patrol beacons (ambient_venus); what a player uses is this world's: one terminal at each post, in a bundle
# of its own for each public area (the files beside this one), so a beacon is dead outside of a patrol.
# One phase that does not end: a patrol lasts until the player leaves it. Row: the names. Capture (one
# recorded patrol of build 51539): the answer about 2 s after the use, one objective record for each
# mission, its counter. One mission at a time: no beacon can be used while one runs. The voices are the row's own
# (venus_patrol_controller.patrol_audio). Ours: which terminal has which mission (but for 0 of them, see the
# README), their order, and the numbers. Written: kill, collect, VIP, race, Taken and scan missions and surveys, and the
# hidden one, which no beacon gives.

@activity_bundle(0x7cf2807b)
@activity("patrol_shat_com01")
@phase("patrol")

patrol_shat_com01_patrol patrol
patrol_shat_com01_controller venus_patrol_controller
patrol_shat_com01_kill patrol_kill_enemy
patrol_shat_com01_kill patrol_kill_enemy_1
patrol_shat_com01_sighting patrol_sighting_caldera
patrol_shat_com01_sighting patrol_sighting_headlands
patrol_shat_com01_sighting patrol_sighting_plaza
patrol_shat_com01_sighting patrol_sighting_shat
patrol_shat_com01_sighting patrol_sighting_shat_1
patrol_shat_com01_sighting patrol_sighting_warpruins
patrol_shat_com01_loot patrol_loot_vex_all_weapon
patrol_shat_com01_loot patrol_loot_vex_all_armor_a
patrol_shat_com01_loot patrol_loot_fallen_all_weapon
patrol_shat_com01_loot patrol_loot_fallen_all_armor_a
patrol_shat_com01_loot patrol_loot_vex_all_armor_b
patrol_shat_com01_vip patrol_kill_vip_mino_eng
patrol_shat_com01_vip patrol_kill_vip_mino_low
patrol_shat_com01_vip patrol_kill_vip_hobgob_low
patrol_shat_com01_vip patrol_kill_vip_serv_ent
patrol_shat_com01_vip patrol_kill_vip_mino_ent
patrol_shat_com01_vip patrol_kill_vip_hobgob_eng
patrol_shat_com01_vip patrol_kill_vip_shank_arc
patrol_shat_com01_vip patrol_kill_vip_serv_arc
patrol_shat_com01_vip patrol_kill_vip_capt_sou
patrol_shat_com01_vip patrol_kill_vip_vand_sou
patrol_shat_com01_race_16 com_patrol_race_complex
patrol_shat_com01_race_16 com_patrol_race_fallen_caldera
patrol_shat_com01_taken_hunt com_patrol_taken_hunt_draksis
patrol_shat_com01_taken_hunt com_patrol_taken_hunt_zydron
patrol_shat_com01_unknown com_patrol_unknown
patrol_shat_com01_scan patrol_scan_nm_1
patrol_shat_com01_scan patrol_scan_weap_1
patrol_shat_com01_scan patrol_scan_fwc_1
patrol_shat_com01_scan patrol_scan_fwc
patrol_shat_com01_scan patrol_scan_do_1
patrol_shat_com01_scan patrol_scan_crypt
patrol_shat_com01_scan patrol_scan_nm
patrol_shat_com01_scan patrol_scan_do
patrol_shat_com01_scan patrol_scan_crypt_1
patrol_shat_com01_scan patrol_scan_shader
patrol_shat_com01_scan patrol_scan_ship
patrol_shat_com01_scan patrol_scan_weap
patrol_shat_com01_scan patrol_scan_shader_1
encounter_handle bundle_327feb25  # slice set 24
encounter_handle bundle_989b80a8  # slice set 32
encounter_handle bundle_96a02967  # slice set 72
encounter_handle bundle_002ade5c  # slice set 80
encounter_handle bundle_df9b907e  # slice set 120
encounter_handle bundle_145ba144  # slice set 160
encounter_handle bundle_2ccfb3ac  # slice set 224
encounter_handle bundle_4c21c63b  # private: sq_vip_kill_hobgob0_low, sq_vip_kill_mino0_low
encounter_handle bundle_7d911132  # private: taken_hunt_northern_tides, taken_hunt_northern_tides_ultra_group
encounter_handle bundle_7e0c3a5b  # private: taken_hunt_dock, taken_hunt_dock_ultra_group
encounter_handle bundle_ba973efe  # private: sq_vip_kill_serv0_arc, sq_vip_kill_shank0_arc
encounter_handle bundle_df78b3bc  # private: sq_vip_kill_mino0_ent, sq_vip_kill_serv0_ent
encounter_handle bundle_e9f3c958  # private: sq_vip_kill_capt_sou, sq_vip_kill_vand_sou, taken_hunt_southern_tides
encounter_handle bundle_f0a13708  # private: taken_hunt_thieves_den
encounter_handle bundle_ff600c61  # private: sq_patrol_vip_hobgob_eng, sq_patrol_vip_minotaur_eng
bool busy = false  # a mission is taken: no beacon can be used until it is over
int wanted = 0  # which one, by its place in the list above; 0 once it runs
int finished = 0  # how many were done

@startup()
script ss_patrol_shat_com01():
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
        patrol_sighting_caldera.drop()
        patrol_sighting_headlands.drop()
        patrol_sighting_plaza.drop()
        patrol_sighting_shat.drop()
        patrol_sighting_shat_1.drop()
        patrol_sighting_warpruins.drop()
        patrol_loot_vex_all_weapon.drop()
        patrol_loot_vex_all_armor_a.drop()
        patrol_loot_fallen_all_weapon.drop()
        patrol_loot_fallen_all_armor_a.drop()
        patrol_loot_vex_all_armor_b.drop()
        patrol_kill_vip_mino_eng.drop()
        patrol_kill_vip_mino_low.drop()
        patrol_kill_vip_hobgob_low.drop()
        patrol_kill_vip_serv_ent.drop()
        patrol_kill_vip_mino_ent.drop()
        patrol_kill_vip_hobgob_eng.drop()
        patrol_kill_vip_shank_arc.drop()
        patrol_kill_vip_serv_arc.drop()
        patrol_kill_vip_capt_sou.drop()
        patrol_kill_vip_vand_sou.drop()
        com_patrol_race_complex.drop()
        com_patrol_race_fallen_caldera.drop()
        com_patrol_taken_hunt_draksis.drop()
        com_patrol_taken_hunt_zydron.drop()
        patrol_scan_nm_1.drop()
        patrol_scan_weap_1.drop()
        patrol_scan_fwc_1.drop()
        patrol_scan_fwc.drop()
        patrol_scan_do_1.drop()
        patrol_scan_crypt.drop()
        patrol_scan_nm.drop()
        patrol_scan_do.drop()
        patrol_scan_crypt_1.drop()
        patrol_scan_shader.drop()
        patrol_scan_ship.drop()
        patrol_scan_weap.drop()
        patrol_scan_shader_1.drop()

@startup()
script sc_missions():
    int mission = 0
    int drops = 0
    while true:
        sleep_until(wanted != 0)
        if wanted < 28:
            venus_patrol_controller.patrol_audio.speak_to(user_class())
        if wanted == 28:
            venus_patrol_controller.patrol_audio.speak(6)
        if wanted == 29:
            venus_patrol_controller.patrol_audio.speak(9)
        if wanted == 30:
            venus_patrol_controller.patrol_audio.speak(5)
        if wanted == 31:
            venus_patrol_controller.patrol_audio.speak(5)
        if wanted == 32:
            venus_patrol_controller.patrol_audio.speak(4)
        if wanted == 33:
            venus_patrol_controller.patrol_audio.speak(3)
        if wanted == 34:
            venus_patrol_controller.patrol_audio.speak(6)
        if wanted == 35:
            venus_patrol_controller.patrol_audio.speak(4)
        if wanted == 36:
            venus_patrol_controller.patrol_audio.speak(3)
        if wanted == 37:
            venus_patrol_controller.patrol_audio.speak(7)
        if wanted == 38:
            venus_patrol_controller.patrol_audio.speak(8)
        if wanted == 39:
            venus_patrol_controller.patrol_audio.speak(9)
        if wanted == 40:
            venus_patrol_controller.patrol_audio.speak(7)
        sleep(2)  # capture: the host answered about 2 s after the use
        mission = wanted
        wanted = 0
        drops = missions_dropped()
        if mission == 1:
            patrol_kill_enemy.run()
        if mission == 2:
            patrol_kill_enemy_1.run()
        if mission == 3:
            patrol_sighting_caldera.run()
        if mission == 4:
            patrol_sighting_headlands.run()
        if mission == 5:
            patrol_sighting_plaza.run()
        if mission == 6:
            patrol_sighting_shat.run()
        if mission == 7:
            patrol_sighting_shat_1.run()
        if mission == 8:
            patrol_sighting_warpruins.run()
        if mission == 9:
            patrol_loot_vex_all_weapon.run()
        if mission == 10:
            patrol_loot_vex_all_armor_a.run()
        if mission == 11:
            patrol_loot_fallen_all_weapon.run()
        if mission == 12:
            patrol_loot_fallen_all_armor_a.run()
        if mission == 13:
            patrol_loot_vex_all_armor_b.run()
        if mission == 14:
            patrol_kill_vip_mino_eng.run(bundle_ff600c61.sq_patrol_vip_minotaur_eng)
        if mission == 15:
            patrol_kill_vip_mino_low.run(bundle_4c21c63b.sq_vip_kill_mino0_low)
        if mission == 16:
            patrol_kill_vip_hobgob_low.run(bundle_4c21c63b.sq_vip_kill_hobgob0_low)
        if mission == 17:
            patrol_kill_vip_serv_ent.run(bundle_df78b3bc.sq_vip_kill_serv0_ent)
        if mission == 18:
            patrol_kill_vip_mino_ent.run(bundle_df78b3bc.sq_vip_kill_mino0_ent)
        if mission == 19:
            patrol_kill_vip_hobgob_eng.run(bundle_ff600c61.sq_patrol_vip_hobgob_eng)
        if mission == 20:
            patrol_kill_vip_shank_arc.run(bundle_ba973efe.sq_vip_kill_shank0_arc)
        if mission == 21:
            patrol_kill_vip_serv_arc.run(bundle_ba973efe.sq_vip_kill_serv0_arc)
        if mission == 22:
            patrol_kill_vip_capt_sou.run(bundle_e9f3c958.sq_vip_kill_capt_sou)
        if mission == 23:
            patrol_kill_vip_vand_sou.run(bundle_e9f3c958.sq_vip_kill_vand_sou)
        if mission == 24:
            com_patrol_race_complex.run()
        if mission == 25:
            com_patrol_race_fallen_caldera.run()
        if mission == 26:
            com_patrol_taken_hunt_draksis.run(bundle_f0a13708.taken_hunt_thieves_den, bundle_7e0c3a5b.taken_hunt_dock, 2, bundle_7e0c3a5b.taken_hunt_dock_ultra_group)
        if mission == 27:
            com_patrol_taken_hunt_zydron.run(bundle_e9f3c958.taken_hunt_southern_tides, bundle_7d911132.taken_hunt_northern_tides, 2, bundle_7d911132.taken_hunt_northern_tides_ultra_group)
        if mission == 28:
            patrol_scan_nm_1.run()
        if mission == 29:
            patrol_scan_weap_1.run()
        if mission == 30:
            patrol_scan_fwc_1.run()
        if mission == 31:
            patrol_scan_fwc.run()
        if mission == 32:
            patrol_scan_do_1.run()
        if mission == 33:
            patrol_scan_crypt.run()
        if mission == 34:
            patrol_scan_nm.run()
        if mission == 35:
            patrol_scan_do.run()
        if mission == 36:
            patrol_scan_crypt_1.run()
        if mission == 37:
            patrol_scan_shader.run()
        if mission == 38:
            patrol_scan_ship.run()
        if mission == 39:
            patrol_scan_weap.run()
        if mission == 40:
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
                venus_patrol_controller.patrol_audio.speak_to(user_class())
                com_patrol_unknown.run()
                busy = false

# Slice set 24: patrol_loot_vex_all_weapon, then patrol_kill_vip_mino_eng, then patrol_kill_enemy, and again
@startup()
script sc_24_patrol_terminal():
    int turn = 0
    bundle_327feb25.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_327feb25.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 9  # patrol_loot_vex_all_weapon
            if turn == 1:
                wanted = 14  # patrol_kill_vip_mino_eng
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 3:
                turn = 0
        bundle_327feb25.patrol_terminal.disarm()
        if turn == 0:
            bundle_327feb25.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_327feb25.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_327feb25.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_327feb25.patrol_terminal.arm()

# Slice set 32: com_patrol_race_complex, then patrol_loot_vex_all_armor_a, then patrol_kill_vip_mino_low, then patrol_scan_nm_1, then patrol_kill_enemy, and again
@startup()
script sc_32_patrol_terminal():
    int turn = 0
    bundle_989b80a8.patrol_terminal.mission_is(8)
    while true:
        sleep_until(bundle_989b80a8.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 24  # com_patrol_race_complex
            if turn == 1:
                wanted = 10  # patrol_loot_vex_all_armor_a
            if turn == 2:
                wanted = 15  # patrol_kill_vip_mino_low
            if turn == 3:
                wanted = 28  # patrol_scan_nm_1
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_989b80a8.patrol_terminal.disarm()
        if turn == 0:
            bundle_989b80a8.patrol_terminal.mission_is(8)
        if turn == 1:
            bundle_989b80a8.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_989b80a8.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_989b80a8.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_989b80a8.patrol_terminal.mission_is(2)
        sleep_until(not busy)
        bundle_989b80a8.patrol_terminal.arm()

# Slice set 32: patrol_loot_vex_all_weapon, then patrol_kill_vip_hobgob_low, then patrol_scan_weap_1, then patrol_kill_enemy, then com_patrol_race_complex, and again
@startup()
script sc_32_patrol_terminal_1():
    int turn = 0
    bundle_989b80a8.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_989b80a8.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 9  # patrol_loot_vex_all_weapon
            if turn == 1:
                wanted = 16  # patrol_kill_vip_hobgob_low
            if turn == 2:
                wanted = 29  # patrol_scan_weap_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 24  # com_patrol_race_complex
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_989b80a8.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_989b80a8.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_989b80a8.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_989b80a8.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_989b80a8.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_989b80a8.patrol_terminal_1.mission_is(8)
        sleep_until(not busy)
        bundle_989b80a8.patrol_terminal_1.arm()

# Slice set 32: patrol_kill_vip_mino_low, then patrol_scan_fwc_1, then patrol_kill_enemy_1, then com_patrol_race_complex, then patrol_loot_vex_all_armor_a, and again
@startup()
script sc_32_patrol_terminal_2():
    int turn = 0
    bundle_989b80a8.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_989b80a8.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 15  # patrol_kill_vip_mino_low
            if turn == 1:
                wanted = 30  # patrol_scan_fwc_1
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 24  # com_patrol_race_complex
            if turn == 4:
                wanted = 10  # patrol_loot_vex_all_armor_a
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_989b80a8.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_989b80a8.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_989b80a8.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_989b80a8.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_989b80a8.patrol_terminal_2.mission_is(8)
        if turn == 4:
            bundle_989b80a8.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_989b80a8.patrol_terminal_2.arm()

# Slice set 72: com_patrol_taken_hunt_draksis, then com_patrol_race_fallen_caldera, then patrol_loot_fallen_all_weapon, then patrol_kill_vip_serv_ent, then patrol_scan_fwc, then patrol_kill_enemy, then patrol_sighting_caldera, and again
@startup()
script sc_72_patrol_terminal():
    int turn = 0
    bundle_96a02967.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_96a02967.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 26  # com_patrol_taken_hunt_draksis
            if turn == 1:
                wanted = 25  # com_patrol_race_fallen_caldera
            if turn == 2:
                wanted = 11  # patrol_loot_fallen_all_weapon
            if turn == 3:
                wanted = 17  # patrol_kill_vip_serv_ent
            if turn == 4:
                wanted = 31  # patrol_scan_fwc
            if turn == 5:
                wanted = 1  # patrol_kill_enemy
            if turn == 6:
                wanted = 3  # patrol_sighting_caldera
            turn = turn + 1
            if turn == 7:
                turn = 0
        bundle_96a02967.patrol_terminal.disarm()
        if turn == 0:
            bundle_96a02967.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_96a02967.patrol_terminal.mission_is(8)
        if turn == 2:
            bundle_96a02967.patrol_terminal.mission_is(4)
        if turn == 3:
            bundle_96a02967.patrol_terminal.mission_is(1)
        if turn == 4:
            bundle_96a02967.patrol_terminal.mission_is(5)
        if turn == 5:
            bundle_96a02967.patrol_terminal.mission_is(2)
        if turn == 6:
            bundle_96a02967.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_96a02967.patrol_terminal.arm()

# Slice set 72: com_patrol_race_fallen_caldera, then patrol_loot_fallen_all_armor_a, then patrol_kill_vip_mino_ent, then patrol_scan_do_1, then patrol_kill_enemy, then patrol_sighting_caldera, then com_patrol_taken_hunt_draksis, and again
@startup()
script sc_72_patrol_terminal_1():
    int turn = 0
    bundle_96a02967.patrol_terminal_1.mission_is(8)
    while true:
        sleep_until(bundle_96a02967.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 25  # com_patrol_race_fallen_caldera
            if turn == 1:
                wanted = 12  # patrol_loot_fallen_all_armor_a
            if turn == 2:
                wanted = 18  # patrol_kill_vip_mino_ent
            if turn == 3:
                wanted = 32  # patrol_scan_do_1
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 3  # patrol_sighting_caldera
            if turn == 6:
                wanted = 26  # com_patrol_taken_hunt_draksis
            turn = turn + 1
            if turn == 7:
                turn = 0
        bundle_96a02967.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_96a02967.patrol_terminal_1.mission_is(8)
        if turn == 1:
            bundle_96a02967.patrol_terminal_1.mission_is(4)
        if turn == 2:
            bundle_96a02967.patrol_terminal_1.mission_is(1)
        if turn == 3:
            bundle_96a02967.patrol_terminal_1.mission_is(5)
        if turn == 4:
            bundle_96a02967.patrol_terminal_1.mission_is(2)
        if turn == 5:
            bundle_96a02967.patrol_terminal_1.mission_is(6)
        if turn == 6:
            bundle_96a02967.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_96a02967.patrol_terminal_1.arm()

# Slice set 80: patrol_loot_vex_all_armor_b, then patrol_kill_vip_hobgob_eng, then patrol_scan_crypt, then patrol_kill_enemy, then patrol_sighting_headlands, and again
@startup()
script sc_80_patrol_terminal():
    int turn = 0
    bundle_002ade5c.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_002ade5c.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 13  # patrol_loot_vex_all_armor_b
            if turn == 1:
                wanted = 19  # patrol_kill_vip_hobgob_eng
            if turn == 2:
                wanted = 33  # patrol_scan_crypt
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 4  # patrol_sighting_headlands
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_002ade5c.patrol_terminal.disarm()
        if turn == 0:
            bundle_002ade5c.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_002ade5c.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_002ade5c.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_002ade5c.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_002ade5c.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_002ade5c.patrol_terminal.arm()

# Slice set 80: patrol_kill_vip_mino_eng, then patrol_scan_nm, then patrol_kill_enemy, then patrol_sighting_headlands, then patrol_loot_vex_all_weapon, and again
@startup()
script sc_80_patrol_terminal_1():
    int turn = 0
    bundle_002ade5c.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_002ade5c.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 14  # patrol_kill_vip_mino_eng
            if turn == 1:
                wanted = 34  # patrol_scan_nm
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 4  # patrol_sighting_headlands
            if turn == 4:
                wanted = 9  # patrol_loot_vex_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_002ade5c.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_002ade5c.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_002ade5c.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_002ade5c.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_002ade5c.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_002ade5c.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_002ade5c.patrol_terminal_1.arm()

# Slice set 80: patrol_scan_crypt, then patrol_kill_enemy_1, then patrol_sighting_headlands, then patrol_loot_vex_all_armor_b, then patrol_kill_vip_hobgob_eng, and again
@startup()
script sc_80_patrol_terminal_2():
    int turn = 0
    bundle_002ade5c.patrol_terminal_2.mission_is(5)
    while true:
        sleep_until(bundle_002ade5c.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 33  # patrol_scan_crypt
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 4  # patrol_sighting_headlands
            if turn == 3:
                wanted = 13  # patrol_loot_vex_all_armor_b
            if turn == 4:
                wanted = 19  # patrol_kill_vip_hobgob_eng
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_002ade5c.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_002ade5c.patrol_terminal_2.mission_is(5)
        if turn == 1:
            bundle_002ade5c.patrol_terminal_2.mission_is(2)
        if turn == 2:
            bundle_002ade5c.patrol_terminal_2.mission_is(6)
        if turn == 3:
            bundle_002ade5c.patrol_terminal_2.mission_is(4)
        if turn == 4:
            bundle_002ade5c.patrol_terminal_2.mission_is(1)
        sleep_until(not busy)
        bundle_002ade5c.patrol_terminal_2.arm()

# Slice set 120: patrol_loot_vex_all_weapon, then patrol_kill_vip_shank_arc, then patrol_scan_do, then patrol_kill_enemy, then patrol_sighting_plaza, and again
@startup()
script sc_120_patrol_terminal():
    int turn = 0
    bundle_df9b907e.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_df9b907e.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 9  # patrol_loot_vex_all_weapon
            if turn == 1:
                wanted = 20  # patrol_kill_vip_shank_arc
            if turn == 2:
                wanted = 35  # patrol_scan_do
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 5  # patrol_sighting_plaza
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_df9b907e.patrol_terminal.disarm()
        if turn == 0:
            bundle_df9b907e.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_df9b907e.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_df9b907e.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_df9b907e.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_df9b907e.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_df9b907e.patrol_terminal.arm()

# Slice set 120: patrol_kill_vip_serv_arc, then patrol_scan_crypt_1, then patrol_kill_enemy, then patrol_sighting_plaza, then patrol_loot_fallen_all_weapon, and again
@startup()
script sc_120_patrol_terminal_1():
    int turn = 0
    bundle_df9b907e.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_df9b907e.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 21  # patrol_kill_vip_serv_arc
            if turn == 1:
                wanted = 36  # patrol_scan_crypt_1
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 5  # patrol_sighting_plaza
            if turn == 4:
                wanted = 11  # patrol_loot_fallen_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_df9b907e.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_df9b907e.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_df9b907e.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_df9b907e.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_df9b907e.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_df9b907e.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_df9b907e.patrol_terminal_1.arm()

# Slice set 160: patrol_loot_fallen_all_armor_a, then patrol_kill_vip_mino_ent, then patrol_scan_shader, then patrol_kill_enemy, then patrol_sighting_shat, and again
@startup()
script sc_160_patrol_terminal():
    int turn = 0
    bundle_145ba144.patrol_terminal.mission_is(4)
    while true:
        sleep_until(bundle_145ba144.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 12  # patrol_loot_fallen_all_armor_a
            if turn == 1:
                wanted = 18  # patrol_kill_vip_mino_ent
            if turn == 2:
                wanted = 37  # patrol_scan_shader
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 6  # patrol_sighting_shat
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_145ba144.patrol_terminal.disarm()
        if turn == 0:
            bundle_145ba144.patrol_terminal.mission_is(4)
        if turn == 1:
            bundle_145ba144.patrol_terminal.mission_is(1)
        if turn == 2:
            bundle_145ba144.patrol_terminal.mission_is(5)
        if turn == 3:
            bundle_145ba144.patrol_terminal.mission_is(2)
        if turn == 4:
            bundle_145ba144.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_145ba144.patrol_terminal.arm()

# Slice set 160: patrol_kill_vip_serv_ent, then patrol_scan_ship, then patrol_kill_enemy, then patrol_sighting_shat_1, then patrol_loot_fallen_all_weapon, and again
@startup()
script sc_160_patrol_terminal_1():
    int turn = 0
    bundle_145ba144.patrol_terminal_1.mission_is(1)
    while true:
        sleep_until(bundle_145ba144.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 17  # patrol_kill_vip_serv_ent
            if turn == 1:
                wanted = 38  # patrol_scan_ship
            if turn == 2:
                wanted = 1  # patrol_kill_enemy
            if turn == 3:
                wanted = 7  # patrol_sighting_shat_1
            if turn == 4:
                wanted = 11  # patrol_loot_fallen_all_weapon
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_145ba144.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_145ba144.patrol_terminal_1.mission_is(1)
        if turn == 1:
            bundle_145ba144.patrol_terminal_1.mission_is(5)
        if turn == 2:
            bundle_145ba144.patrol_terminal_1.mission_is(2)
        if turn == 3:
            bundle_145ba144.patrol_terminal_1.mission_is(6)
        if turn == 4:
            bundle_145ba144.patrol_terminal_1.mission_is(4)
        sleep_until(not busy)
        bundle_145ba144.patrol_terminal_1.arm()

# Slice set 160: patrol_scan_shader, then patrol_kill_enemy_1, then patrol_sighting_shat, then patrol_loot_fallen_all_armor_a, then patrol_kill_vip_mino_ent, and again
@startup()
script sc_160_patrol_terminal_2():
    int turn = 0
    bundle_145ba144.patrol_terminal_2.mission_is(5)
    while true:
        sleep_until(bundle_145ba144.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 37  # patrol_scan_shader
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 6  # patrol_sighting_shat
            if turn == 3:
                wanted = 12  # patrol_loot_fallen_all_armor_a
            if turn == 4:
                wanted = 18  # patrol_kill_vip_mino_ent
            turn = turn + 1
            if turn == 5:
                turn = 0
        bundle_145ba144.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_145ba144.patrol_terminal_2.mission_is(5)
        if turn == 1:
            bundle_145ba144.patrol_terminal_2.mission_is(2)
        if turn == 2:
            bundle_145ba144.patrol_terminal_2.mission_is(6)
        if turn == 3:
            bundle_145ba144.patrol_terminal_2.mission_is(4)
        if turn == 4:
            bundle_145ba144.patrol_terminal_2.mission_is(1)
        sleep_until(not busy)
        bundle_145ba144.patrol_terminal_2.arm()

# Slice set 224: com_patrol_taken_hunt_zydron, then patrol_loot_vex_all_armor_a, then patrol_kill_vip_capt_sou, then patrol_scan_weap, then patrol_kill_enemy, then patrol_sighting_warpruins, and again
@startup()
script sc_224_patrol_terminal():
    int turn = 0
    bundle_2ccfb3ac.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_2ccfb3ac.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 27  # com_patrol_taken_hunt_zydron
            if turn == 1:
                wanted = 10  # patrol_loot_vex_all_armor_a
            if turn == 2:
                wanted = 22  # patrol_kill_vip_capt_sou
            if turn == 3:
                wanted = 39  # patrol_scan_weap
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 8  # patrol_sighting_warpruins
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_2ccfb3ac.patrol_terminal.disarm()
        if turn == 0:
            bundle_2ccfb3ac.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_2ccfb3ac.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_2ccfb3ac.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_2ccfb3ac.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_2ccfb3ac.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_2ccfb3ac.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_2ccfb3ac.patrol_terminal.arm()

# Slice set 224: patrol_loot_vex_all_armor_b, then patrol_kill_vip_vand_sou, then patrol_scan_shader_1, then patrol_kill_enemy, then patrol_sighting_warpruins, then com_patrol_taken_hunt_zydron, and again
@startup()
script sc_224_patrol_terminal_1():
    int turn = 0
    bundle_2ccfb3ac.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_2ccfb3ac.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 13  # patrol_loot_vex_all_armor_b
            if turn == 1:
                wanted = 23  # patrol_kill_vip_vand_sou
            if turn == 2:
                wanted = 40  # patrol_scan_shader_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 8  # patrol_sighting_warpruins
            if turn == 5:
                wanted = 27  # com_patrol_taken_hunt_zydron
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_2ccfb3ac.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_2ccfb3ac.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_2ccfb3ac.patrol_terminal_1.arm()
