# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_accel_com01\patrol_accel_com01.es
#
# Patrol the Moon (activity 96, and its older copy 9), on the patrol's own host. A public area's instance has the posts of
# the patrol beacons (ambient_moon); what a player uses is this world's: one terminal at each post, in a bundle
# of its own for each public area (the files beside this one), so a beacon is dead outside of a patrol.
# One phase that does not end: a patrol lasts until the player leaves it. Row: the names. Capture (one
# recorded patrol of build 51539): the answer about 2 s after the use, one objective record for each
# mission, its counter. One mission at a time: no beacon can be used while one runs. The voices are the row's own
# (moon_patrol_controller.patrol_audio). Ours: which terminal has which mission (but for 0 of them, see the
# README), their order, and the numbers. Written: kill, collect, VIP, race, Taken and scan missions and surveys, and the
# hidden one, which no beacon gives.

@activity_bundle(0x349cdad1)
@activity("patrol_accel_com01")
@phase("patrol")

patrol_accel_com01_patrol patrol
patrol_accel_com01_controller moon_patrol_controller
patrol_accel_com01_kill patrol_kill_enemy
patrol_accel_com01_kill patrol_kill_enemy_1
patrol_accel_com01_sighting patrol_sighting_accel
patrol_accel_com01_sighting patrol_sighting_hellmouth
patrol_accel_com01_sighting patrol_sighting_moonbase
patrol_accel_com01_sighting patrol_sighting_moonbase_1
patrol_accel_com01_loot patrol_loot_fallen_all_weapon
patrol_accel_com01_loot patrol_loot_fallen_all_armor_b
patrol_accel_com01_loot patrol_loot_hive_all_armor_b
patrol_accel_com01_vip patrol_kill_vip_wizard_wisdom
patrol_accel_com01_vip patrol_kill_vip_ogre_wisdom
patrol_accel_com01_vip patrol_kill_vip_ogre_upper
patrol_accel_com01_vip patrol_kill_vip_wizard_upper
patrol_accel_com01_vip patrol_kill_vip_wizard_launch
patrol_accel_com01_vip patrol_kill_vip_ogre_launch
patrol_accel_com01_race_17 com_patrol_race_hellmouth
patrol_accel_com01_race_17 com_patrol_race_moonbase
patrol_accel_com01_taken_hunt com_patrol_taken_hunt_sardok
patrol_accel_com01_unknown com_patrol_unknown
patrol_accel_com01_scan patrol_scan_weap
patrol_accel_com01_scan patrol_scan_nm_1
patrol_accel_com01_scan patrol_scan_do_1
patrol_accel_com01_scan patrol_scan_fwc
patrol_accel_com01_scan patrol_scan_shader
patrol_accel_com01_scan patrol_scan_weap_1
patrol_accel_com01_scan patrol_scan_crypt
patrol_accel_com01_scan patrol_scan_do
patrol_accel_com01_scan patrol_scan_nm
patrol_accel_com01_scan patrol_scan_fwc_1
encounter_handle bundle_63a482a1  # slice set 8
encounter_handle bundle_98116e7a  # slice set 16
encounter_handle bundle_6d28e30a  # slice set 48
encounter_handle bundle_804ce11d  # private: sq_patrol_vip_ogre_upper, sq_patrol_vip_wizard_upper
encounter_handle bundle_acc3e827  # private: sq_patrol_vip_ogre_launch, sq_patrol_vip_wizard_launch
encounter_handle bundle_f98e4c87  # private: sq_patrol_vip_ogre_wisdom, sq_patrol_vip_wizard_wisdom, taken_hunt_wisdom
encounter_handle bundle_fe7a503e  # private: taken_hunt_reactor, taken_hunt_reactor_ultra_group
bool busy = false  # a mission is taken: no beacon can be used until it is over
int wanted = 0  # which one, by its place in the list above; 0 once it runs
int finished = 0  # how many were done

@startup()
script ss_patrol_accel_com01():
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
        patrol_sighting_accel.drop()
        patrol_sighting_hellmouth.drop()
        patrol_sighting_moonbase.drop()
        patrol_sighting_moonbase_1.drop()
        patrol_loot_fallen_all_weapon.drop()
        patrol_loot_fallen_all_armor_b.drop()
        patrol_loot_hive_all_armor_b.drop()
        patrol_kill_vip_wizard_wisdom.drop()
        patrol_kill_vip_ogre_wisdom.drop()
        patrol_kill_vip_ogre_upper.drop()
        patrol_kill_vip_wizard_upper.drop()
        patrol_kill_vip_wizard_launch.drop()
        patrol_kill_vip_ogre_launch.drop()
        com_patrol_race_hellmouth.drop()
        com_patrol_race_moonbase.drop()
        com_patrol_taken_hunt_sardok.drop()
        patrol_scan_weap.drop()
        patrol_scan_nm_1.drop()
        patrol_scan_do_1.drop()
        patrol_scan_fwc.drop()
        patrol_scan_shader.drop()
        patrol_scan_weap_1.drop()
        patrol_scan_crypt.drop()
        patrol_scan_do.drop()
        patrol_scan_nm.drop()
        patrol_scan_fwc_1.drop()

@startup()
script sc_missions():
    int mission = 0
    int drops = 0
    while true:
        sleep_until(wanted != 0)
        if wanted < 19:
            moon_patrol_controller.patrol_audio.speak_to(user_class())
        if wanted == 19:
            moon_patrol_controller.patrol_audio.speak(9)
        if wanted == 20:
            moon_patrol_controller.patrol_audio.speak(6)
        if wanted == 21:
            moon_patrol_controller.patrol_audio.speak(4)
        if wanted == 22:
            moon_patrol_controller.patrol_audio.speak(5)
        if wanted == 23:
            moon_patrol_controller.patrol_audio.speak(7)
        if wanted == 24:
            moon_patrol_controller.patrol_audio.speak(9)
        if wanted == 25:
            moon_patrol_controller.patrol_audio.speak(3)
        if wanted == 26:
            moon_patrol_controller.patrol_audio.speak(4)
        if wanted == 27:
            moon_patrol_controller.patrol_audio.speak(6)
        if wanted == 28:
            moon_patrol_controller.patrol_audio.speak(5)
        sleep(2)  # capture: the host answered about 2 s after the use
        mission = wanted
        wanted = 0
        drops = missions_dropped()
        if mission == 1:
            patrol_kill_enemy.run()
        if mission == 2:
            patrol_kill_enemy_1.run()
        if mission == 3:
            patrol_sighting_accel.run()
        if mission == 4:
            patrol_sighting_hellmouth.run()
        if mission == 5:
            patrol_sighting_moonbase.run()
        if mission == 6:
            patrol_sighting_moonbase_1.run()
        if mission == 7:
            patrol_loot_fallen_all_weapon.run()
        if mission == 8:
            patrol_loot_fallen_all_armor_b.run()
        if mission == 9:
            patrol_loot_hive_all_armor_b.run()
        if mission == 10:
            patrol_kill_vip_wizard_wisdom.run(bundle_f98e4c87.sq_patrol_vip_wizard_wisdom)
        if mission == 11:
            patrol_kill_vip_ogre_wisdom.run(bundle_f98e4c87.sq_patrol_vip_ogre_wisdom)
        if mission == 12:
            patrol_kill_vip_ogre_upper.run(bundle_804ce11d.sq_patrol_vip_ogre_upper)
        if mission == 13:
            patrol_kill_vip_wizard_upper.run(bundle_804ce11d.sq_patrol_vip_wizard_upper)
        if mission == 14:
            patrol_kill_vip_wizard_launch.run(bundle_acc3e827.sq_patrol_vip_wizard_launch)
        if mission == 15:
            patrol_kill_vip_ogre_launch.run(bundle_acc3e827.sq_patrol_vip_ogre_launch)
        if mission == 16:
            com_patrol_race_hellmouth.run()
        if mission == 17:
            com_patrol_race_moonbase.run()
        if mission == 18:
            com_patrol_taken_hunt_sardok.run(bundle_f98e4c87.taken_hunt_wisdom, bundle_fe7a503e.taken_hunt_reactor, 2, bundle_fe7a503e.taken_hunt_reactor_ultra_group)
        if mission == 19:
            patrol_scan_weap.run()
        if mission == 20:
            patrol_scan_nm_1.run()
        if mission == 21:
            patrol_scan_do_1.run()
        if mission == 22:
            patrol_scan_fwc.run()
        if mission == 23:
            patrol_scan_shader.run()
        if mission == 24:
            patrol_scan_weap_1.run()
        if mission == 25:
            patrol_scan_crypt.run()
        if mission == 26:
            patrol_scan_do.run()
        if mission == 27:
            patrol_scan_nm.run()
        if mission == 28:
            patrol_scan_fwc_1.run()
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
                moon_patrol_controller.patrol_audio.speak_to(user_class())
                com_patrol_unknown.run()
                busy = false

# Slice set 8: com_patrol_taken_hunt_sardok, then patrol_loot_fallen_all_weapon, then patrol_kill_vip_wizard_wisdom, then patrol_scan_weap, then patrol_kill_enemy, then patrol_sighting_accel, and again
@startup()
script sc_8_patrol_terminal():
    int turn = 0
    bundle_63a482a1.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_63a482a1.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 18  # com_patrol_taken_hunt_sardok
            if turn == 1:
                wanted = 7  # patrol_loot_fallen_all_weapon
            if turn == 2:
                wanted = 10  # patrol_kill_vip_wizard_wisdom
            if turn == 3:
                wanted = 19  # patrol_scan_weap
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 3  # patrol_sighting_accel
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_63a482a1.patrol_terminal.disarm()
        if turn == 0:
            bundle_63a482a1.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_63a482a1.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_63a482a1.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_63a482a1.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_63a482a1.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_63a482a1.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_63a482a1.patrol_terminal.arm()

# Slice set 8: patrol_loot_fallen_all_armor_b, then patrol_kill_vip_ogre_wisdom, then patrol_scan_nm_1, then patrol_kill_enemy, then patrol_sighting_accel, then com_patrol_taken_hunt_sardok, and again
@startup()
script sc_8_patrol_terminal_1():
    int turn = 0
    bundle_63a482a1.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_63a482a1.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 8  # patrol_loot_fallen_all_armor_b
            if turn == 1:
                wanted = 11  # patrol_kill_vip_ogre_wisdom
            if turn == 2:
                wanted = 20  # patrol_scan_nm_1
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 3  # patrol_sighting_accel
            if turn == 5:
                wanted = 18  # com_patrol_taken_hunt_sardok
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_63a482a1.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_63a482a1.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_63a482a1.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_63a482a1.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_63a482a1.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_63a482a1.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_63a482a1.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_63a482a1.patrol_terminal_1.arm()

# Slice set 8: patrol_kill_vip_wizard_wisdom, then patrol_scan_do_1, then patrol_kill_enemy_1, then patrol_sighting_accel, then com_patrol_taken_hunt_sardok, then patrol_loot_fallen_all_weapon, and again
@startup()
script sc_8_patrol_terminal_2():
    int turn = 0
    bundle_63a482a1.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_63a482a1.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 10  # patrol_kill_vip_wizard_wisdom
            if turn == 1:
                wanted = 21  # patrol_scan_do_1
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 3  # patrol_sighting_accel
            if turn == 4:
                wanted = 18  # com_patrol_taken_hunt_sardok
            if turn == 5:
                wanted = 7  # patrol_loot_fallen_all_weapon
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_63a482a1.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_63a482a1.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_63a482a1.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_63a482a1.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_63a482a1.patrol_terminal_2.mission_is(6)
        if turn == 4:
            bundle_63a482a1.patrol_terminal_2.mission_is(10)
        if turn == 5:
            bundle_63a482a1.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_63a482a1.patrol_terminal_2.arm()

# Slice set 16: com_patrol_taken_hunt_sardok, then com_patrol_race_hellmouth, then patrol_loot_hive_all_armor_b, then patrol_kill_vip_ogre_upper, then patrol_scan_fwc, then patrol_kill_enemy, then patrol_sighting_hellmouth, and again
@startup()
script sc_16_patrol_terminal():
    int turn = 0
    bundle_98116e7a.patrol_terminal.mission_is(10)
    while true:
        sleep_until(bundle_98116e7a.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 18  # com_patrol_taken_hunt_sardok
            if turn == 1:
                wanted = 16  # com_patrol_race_hellmouth
            if turn == 2:
                wanted = 9  # patrol_loot_hive_all_armor_b
            if turn == 3:
                wanted = 12  # patrol_kill_vip_ogre_upper
            if turn == 4:
                wanted = 22  # patrol_scan_fwc
            if turn == 5:
                wanted = 1  # patrol_kill_enemy
            if turn == 6:
                wanted = 4  # patrol_sighting_hellmouth
            turn = turn + 1
            if turn == 7:
                turn = 0
        bundle_98116e7a.patrol_terminal.disarm()
        if turn == 0:
            bundle_98116e7a.patrol_terminal.mission_is(10)
        if turn == 1:
            bundle_98116e7a.patrol_terminal.mission_is(8)
        if turn == 2:
            bundle_98116e7a.patrol_terminal.mission_is(4)
        if turn == 3:
            bundle_98116e7a.patrol_terminal.mission_is(1)
        if turn == 4:
            bundle_98116e7a.patrol_terminal.mission_is(5)
        if turn == 5:
            bundle_98116e7a.patrol_terminal.mission_is(2)
        if turn == 6:
            bundle_98116e7a.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_98116e7a.patrol_terminal.arm()

# Slice set 16: com_patrol_race_hellmouth, then patrol_loot_fallen_all_weapon, then patrol_kill_vip_wizard_upper, then patrol_scan_shader, then patrol_kill_enemy, then patrol_sighting_hellmouth, then com_patrol_taken_hunt_sardok, and again
@startup()
script sc_16_patrol_terminal_1():
    int turn = 0
    bundle_98116e7a.patrol_terminal_1.mission_is(8)
    while true:
        sleep_until(bundle_98116e7a.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 16  # com_patrol_race_hellmouth
            if turn == 1:
                wanted = 7  # patrol_loot_fallen_all_weapon
            if turn == 2:
                wanted = 13  # patrol_kill_vip_wizard_upper
            if turn == 3:
                wanted = 23  # patrol_scan_shader
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 4  # patrol_sighting_hellmouth
            if turn == 6:
                wanted = 18  # com_patrol_taken_hunt_sardok
            turn = turn + 1
            if turn == 7:
                turn = 0
        bundle_98116e7a.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_98116e7a.patrol_terminal_1.mission_is(8)
        if turn == 1:
            bundle_98116e7a.patrol_terminal_1.mission_is(4)
        if turn == 2:
            bundle_98116e7a.patrol_terminal_1.mission_is(1)
        if turn == 3:
            bundle_98116e7a.patrol_terminal_1.mission_is(5)
        if turn == 4:
            bundle_98116e7a.patrol_terminal_1.mission_is(2)
        if turn == 5:
            bundle_98116e7a.patrol_terminal_1.mission_is(6)
        if turn == 6:
            bundle_98116e7a.patrol_terminal_1.mission_is(10)
        sleep_until(not busy)
        bundle_98116e7a.patrol_terminal_1.arm()

# Slice set 16: patrol_loot_hive_all_armor_b, then patrol_kill_vip_ogre_upper, then patrol_scan_weap_1, then patrol_kill_enemy_1, then patrol_sighting_hellmouth, then com_patrol_taken_hunt_sardok, then com_patrol_race_hellmouth, and again
@startup()
script sc_16_patrol_terminal_2():
    int turn = 0
    bundle_98116e7a.patrol_terminal_2.mission_is(4)
    while true:
        sleep_until(bundle_98116e7a.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 9  # patrol_loot_hive_all_armor_b
            if turn == 1:
                wanted = 12  # patrol_kill_vip_ogre_upper
            if turn == 2:
                wanted = 24  # patrol_scan_weap_1
            if turn == 3:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 4:
                wanted = 4  # patrol_sighting_hellmouth
            if turn == 5:
                wanted = 18  # com_patrol_taken_hunt_sardok
            if turn == 6:
                wanted = 16  # com_patrol_race_hellmouth
            turn = turn + 1
            if turn == 7:
                turn = 0
        bundle_98116e7a.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_98116e7a.patrol_terminal_2.mission_is(4)
        if turn == 1:
            bundle_98116e7a.patrol_terminal_2.mission_is(1)
        if turn == 2:
            bundle_98116e7a.patrol_terminal_2.mission_is(5)
        if turn == 3:
            bundle_98116e7a.patrol_terminal_2.mission_is(2)
        if turn == 4:
            bundle_98116e7a.patrol_terminal_2.mission_is(6)
        if turn == 5:
            bundle_98116e7a.patrol_terminal_2.mission_is(10)
        if turn == 6:
            bundle_98116e7a.patrol_terminal_2.mission_is(8)
        sleep_until(not busy)
        bundle_98116e7a.patrol_terminal_2.arm()

# Slice set 48: com_patrol_race_moonbase, then patrol_loot_fallen_all_armor_b, then patrol_kill_vip_wizard_launch, then patrol_scan_crypt, then patrol_kill_enemy, then patrol_sighting_moonbase, and again
@startup()
script sc_48_patrol_terminal():
    int turn = 0
    bundle_6d28e30a.patrol_terminal.mission_is(8)
    while true:
        sleep_until(bundle_6d28e30a.patrol_terminal.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 17  # com_patrol_race_moonbase
            if turn == 1:
                wanted = 8  # patrol_loot_fallen_all_armor_b
            if turn == 2:
                wanted = 14  # patrol_kill_vip_wizard_launch
            if turn == 3:
                wanted = 25  # patrol_scan_crypt
            if turn == 4:
                wanted = 1  # patrol_kill_enemy
            if turn == 5:
                wanted = 5  # patrol_sighting_moonbase
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_6d28e30a.patrol_terminal.disarm()
        if turn == 0:
            bundle_6d28e30a.patrol_terminal.mission_is(8)
        if turn == 1:
            bundle_6d28e30a.patrol_terminal.mission_is(4)
        if turn == 2:
            bundle_6d28e30a.patrol_terminal.mission_is(1)
        if turn == 3:
            bundle_6d28e30a.patrol_terminal.mission_is(5)
        if turn == 4:
            bundle_6d28e30a.patrol_terminal.mission_is(2)
        if turn == 5:
            bundle_6d28e30a.patrol_terminal.mission_is(6)
        sleep_until(not busy)
        bundle_6d28e30a.patrol_terminal.arm()

# Slice set 48: patrol_loot_fallen_all_weapon, then patrol_kill_vip_ogre_launch, then patrol_scan_do, then patrol_kill_enemy, then patrol_sighting_moonbase_1, then com_patrol_race_moonbase, and again
@startup()
script sc_48_patrol_terminal_1():
    int turn = 0
    bundle_6d28e30a.patrol_terminal_1.mission_is(4)
    while true:
        sleep_until(bundle_6d28e30a.patrol_terminal_1.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 7  # patrol_loot_fallen_all_weapon
            if turn == 1:
                wanted = 15  # patrol_kill_vip_ogre_launch
            if turn == 2:
                wanted = 26  # patrol_scan_do
            if turn == 3:
                wanted = 1  # patrol_kill_enemy
            if turn == 4:
                wanted = 6  # patrol_sighting_moonbase_1
            if turn == 5:
                wanted = 17  # com_patrol_race_moonbase
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_6d28e30a.patrol_terminal_1.disarm()
        if turn == 0:
            bundle_6d28e30a.patrol_terminal_1.mission_is(4)
        if turn == 1:
            bundle_6d28e30a.patrol_terminal_1.mission_is(1)
        if turn == 2:
            bundle_6d28e30a.patrol_terminal_1.mission_is(5)
        if turn == 3:
            bundle_6d28e30a.patrol_terminal_1.mission_is(2)
        if turn == 4:
            bundle_6d28e30a.patrol_terminal_1.mission_is(6)
        if turn == 5:
            bundle_6d28e30a.patrol_terminal_1.mission_is(8)
        sleep_until(not busy)
        bundle_6d28e30a.patrol_terminal_1.arm()

# Slice set 48: patrol_kill_vip_wizard_launch, then patrol_scan_nm, then patrol_kill_enemy_1, then patrol_sighting_moonbase, then com_patrol_race_moonbase, then patrol_loot_fallen_all_armor_b, and again
@startup()
script sc_48_patrol_terminal_2():
    int turn = 0
    bundle_6d28e30a.patrol_terminal_2.mission_is(1)
    while true:
        sleep_until(bundle_6d28e30a.patrol_terminal_2.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 14  # patrol_kill_vip_wizard_launch
            if turn == 1:
                wanted = 27  # patrol_scan_nm
            if turn == 2:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 3:
                wanted = 5  # patrol_sighting_moonbase
            if turn == 4:
                wanted = 17  # com_patrol_race_moonbase
            if turn == 5:
                wanted = 8  # patrol_loot_fallen_all_armor_b
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_6d28e30a.patrol_terminal_2.disarm()
        if turn == 0:
            bundle_6d28e30a.patrol_terminal_2.mission_is(1)
        if turn == 1:
            bundle_6d28e30a.patrol_terminal_2.mission_is(5)
        if turn == 2:
            bundle_6d28e30a.patrol_terminal_2.mission_is(2)
        if turn == 3:
            bundle_6d28e30a.patrol_terminal_2.mission_is(6)
        if turn == 4:
            bundle_6d28e30a.patrol_terminal_2.mission_is(8)
        if turn == 5:
            bundle_6d28e30a.patrol_terminal_2.mission_is(4)
        sleep_until(not busy)
        bundle_6d28e30a.patrol_terminal_2.arm()

# Slice set 48: patrol_scan_fwc_1, then patrol_kill_enemy_1, then patrol_sighting_moonbase_1, then com_patrol_race_moonbase, then patrol_loot_fallen_all_weapon, then patrol_kill_vip_ogre_launch, and again
@startup()
script sc_48_patrol_terminal_3():
    int turn = 0
    bundle_6d28e30a.patrol_terminal_3.mission_is(5)
    while true:
        sleep_until(bundle_6d28e30a.patrol_terminal_3.used() or busy)
        if not busy:
            busy = true
            if turn == 0:
                wanted = 28  # patrol_scan_fwc_1
            if turn == 1:
                wanted = 2  # patrol_kill_enemy_1
            if turn == 2:
                wanted = 6  # patrol_sighting_moonbase_1
            if turn == 3:
                wanted = 17  # com_patrol_race_moonbase
            if turn == 4:
                wanted = 7  # patrol_loot_fallen_all_weapon
            if turn == 5:
                wanted = 15  # patrol_kill_vip_ogre_launch
            turn = turn + 1
            if turn == 6:
                turn = 0
        bundle_6d28e30a.patrol_terminal_3.disarm()
        if turn == 0:
            bundle_6d28e30a.patrol_terminal_3.mission_is(5)
        if turn == 1:
            bundle_6d28e30a.patrol_terminal_3.mission_is(2)
        if turn == 2:
            bundle_6d28e30a.patrol_terminal_3.mission_is(6)
        if turn == 3:
            bundle_6d28e30a.patrol_terminal_3.mission_is(8)
        if turn == 4:
            bundle_6d28e30a.patrol_terminal_3.mission_is(4)
        if turn == 5:
            bundle_6d28e30a.patrol_terminal_3.mission_is(1)
        sleep_until(not busy)
        bundle_6d28e30a.patrol_terminal_3.arm()
