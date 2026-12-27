# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_platforming.es
#
# The Hive ships: the encounter of platforming_phase, in bundle 1440387140
# (fnv1("raid_epiphany_platforming")). The party crosses a canal on ships that never
# come back for anybody. One lies at the dock and leaves once somebody is aboard; its
# leaving sends ten more on their way, each made to pass where the one before it ends.
# They lead to a deck in the middle, whose gate shuts as the party comes. Two plates in
# front hold it open for the ferry that goes through, and two behind it for whoever
# stayed at the first two. From there a lift goes up to the Totems.
#
# A ship's way is its object's own: it sets out as soon as it is made (the two that wait
# at a dock, once their device is at 1). So all there is to say is when each of them is
# made and taken away. From the rows: the ships, four of each (_a to _d), so that one
# party can follow another; the docks' and the plates' volumes; the squads with their
# places. From one run of the original (one run is an example): every second here, the
# numbers of bodies and what follows on what, all open values.
#
# Not written, for that run did without them: the ships _02, the ships and the walls of
# a second canal behind the gate (_b_00 to _b_10, o_stage_two_*, _start_c, _final), the
# spawners behind the gate with pt_mid_far_ambush and pt_mid_far_hive_spawners,
# hive_spawner_mid_knights, and what d_chest_exploit_prevention does in the passage that
# is open while the gate is shut.

@activity_bundle(0x55DA9044)
objective obj_canal
@member_counts([{boomer: 1}, {knight: 1, knight_1: 1, knight_2: 1}])
static_array<squad, 2> sq_start_knight
squad sq_mid_boomer
@member_counts({acolytes: 3})
squad sq_mid_acolytes_right
@member_counts({acolytes: 3})
squad sq_mid_acolytes_left
squad sq_mid_knights
squad sq_mid_cleaver_right
squad sq_mid_cleaver_left
squad sq_mid_shrieker
static_array<squad, 2> sq_mid_far_acolytes_hall
raid_epiphany_acolyte_spawner hive_spawner_start_acolytes_1
raid_epiphany_acolyte_spawner hive_spawner_start_acolytes_2
raid_epiphany_acolyte_spawner hive_spawner_mid_acolytes_1
raid_epiphany_acolyte_spawner hive_spawner_mid_acolytes_2
object no_canal_cutter_start
object no_canal_cutter_start_b_a
object no_canal_cutter_start_b_b
object no_canal_cutter_01_a
object no_canal_cutter_01_b
object no_canal_cutter_01_c
object no_canal_cutter_01_d
object no_canal_cutter_03_a
object no_canal_cutter_03_b
object no_canal_cutter_03_c
object no_canal_cutter_03_d
object no_canal_cutter_04_a
object no_canal_cutter_04_b
object no_canal_cutter_04_c
object no_canal_cutter_04_d
object no_canal_cutter_05_a
object no_canal_cutter_05_b
object no_canal_cutter_05_c
object no_canal_cutter_05_d
object no_canal_cutter_06_a
object no_canal_cutter_06_b
object no_canal_cutter_06_c
object no_canal_cutter_06_d
object no_canal_cutter_07_a
object no_canal_cutter_07_b
object no_canal_cutter_07_c
object no_canal_cutter_07_d
object no_canal_cutter_08_a
object no_canal_cutter_08_b
object no_canal_cutter_08_c
object no_canal_cutter_08_d
object no_canal_cutter_09_a
object no_canal_cutter_09_b
object no_canal_cutter_09_c
object no_canal_cutter_09_d
object no_canal_cutter_10_a
object no_canal_cutter_10_b
object no_canal_cutter_10_c
object no_canal_cutter_10_d
object no_canal_cutter_11_a
object no_canal_cutter_11_b
object no_canal_cutter_11_c
object no_canal_cutter_11_d
static_array<object, 8> o_stage_one_platform_pit_a
static_array<object, 8> o_stage_one_platform_pit_b
static_array<object, 2> o_stage_one_railing
object o_stage_one_canal_wall
object no_canal_gravlift_a
object no_canal_gravlift_b
object no_teleporter_source
object no_teleporter_destination_a
object no_teleporter_destination_b
object no_teleporter_destination_c
object no_teleporter_destination_d
object no_teleporter_destination_e
object no_teleporter_destination_f
object no_canal_door
object no_secret_door
object no_door_plate_front_left
object no_door_plate_front_right
object no_door_plate_back_left
object no_door_plate_back_right
device d_canal_door
device d_secret_door
device d_door_plate_front_left
device d_door_plate_front_right
device d_door_plate_back_left
device d_door_plate_back_right
incident_listener feed
player_monitor pm_canal_cutter_start
player_monitor pm_canal_cutter_start_checkpoint
player_monitor pm_canal_cutter_start_b
player_monitor pm_door_plate_front_left
player_monitor pm_door_plate_front_right
player_monitor pm_door_plate_back_left
player_monitor pm_door_plate_back_right
player_monitor pm_encounter_complete
player_trigger pt_canal_b_right_spawns
player_trigger pt_canal_b_left_spawns
player_trigger pt_retreat
player_trigger pt_gate_control
bool said = false

# As the party finds the canal.
@startup()
script ss_platforming():
    for squads in [sq_start_knight, sq_mid_far_acolytes_hall]:
        for sq in squads:
            sq.set_objective(obj_canal)
    for sq in [sq_mid_boomer, sq_mid_acolytes_right, sq_mid_acolytes_left, sq_mid_knights, sq_mid_cleaver_right, sq_mid_cleaver_left, sq_mid_shrieker]:
        sq.set_objective(obj_canal)
    for spawner in [hive_spawner_start_acolytes_1, hive_spawner_start_acolytes_2, hive_spawner_mid_acolytes_1, hive_spawner_mid_acolytes_2]:
        spawner.hive_squad.set_objective(obj_canal)
    for thing in [no_canal_door, no_secret_door, no_door_plate_front_left, no_door_plate_front_right, no_door_plate_back_left, no_door_plate_back_right, o_stage_one_canal_wall]:
        thing.create()
    for things in [o_stage_one_platform_pit_a, o_stage_one_platform_pit_b, o_stage_one_railing]:
        for thing in things:
            thing.create()
    for thing in [no_canal_gravlift_a, no_canal_gravlift_b, no_teleporter_source, no_teleporter_destination_a, no_teleporter_destination_b, no_teleporter_destination_c, no_teleporter_destination_d, no_teleporter_destination_e, no_teleporter_destination_f]:
        thing.create()
    no_canal_cutter_start.create()
    no_canal_cutter_start_b_a.create()

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_mid_boomer.area_entered()

def begin():
    for sq in sq_start_knight:
        sq.set_task(8)
        sq.place()
    sq_mid_boomer.set_task(1)
    sq_mid_boomer.place()
    sq_mid_knights.set_task(4)
    sq_mid_knights.place()
    for sq in [sq_mid_acolytes_left, sq_mid_acolytes_right]:
        sq.set_task(2)
        sq.place()
    for spawner in [hive_spawner_start_acolytes_1, hive_spawner_start_acolytes_2]:
        spawner.hive_squad.set_task(0)
        spawner.spawner_object.snap_device_position(1)
        spawner.spawn()
    pt_canal_b_right_spawns.reset()
    pt_canal_b_left_spawns.reset()
    pt_retreat.reset()
    pt_gate_control.reset()
    sc_dock.wake()
    sc_ferry.wake()
    sc_retreat.wake()
    sc_cleaver_left.wake()
    sc_cleaver_right.wake()
    sc_gate.wake()

def is_crossed():
    return pm_encounter_complete.test_any_inside()

# The party is up at the Totems: whoever of the Hive is left goes away.
def finish():
    for script_of in [sc_dock, sc_ferry, sc_gate, sc_retreat, sc_cleaver_left, sc_cleaver_right]:
        script_of.kill()
    for squads in [sq_start_knight, sq_mid_far_acolytes_hall]:
        for sq in squads:
            sq.activate_temperament("temper_despawn")
    for sq in [sq_mid_boomer, sq_mid_acolytes_right, sq_mid_acolytes_left, sq_mid_knights, sq_mid_cleaver_right, sq_mid_cleaver_left, sq_mid_shrieker]:
        sq.activate_temperament("temper_despawn")
    for spawner in [hive_spawner_start_acolytes_1, hive_spawner_start_acolytes_2, hive_spawner_mid_acolytes_1, hive_spawner_mid_acolytes_2]:
        spawner.hive_squad.activate_temperament("temper_despawn")

# The ship at the dock. It waits for somebody aboard, or on the platform halfway, who needs the next ones too.
script sc_dock():
    party = 0
    while true:
        sleep(3)
        sleep_until(pm_canal_cutter_start.test_any_inside() or pm_canal_cutter_start_checkpoint.test_any_inside(), 0.25)
        sleep(5)
        no_canal_cutter_start.set_device_position(1)
        if party == 0:
            sc_ships_a.restart()
        elif party == 1:
            sc_ships_b.restart()
        elif party == 2:
            sc_ships_c.restart()
        else:
            sc_ships_d.restart()
        party = party + 1
        if party == 4:
            party = 0
        sleep(20.5)
        no_canal_cutter_start.delete_object()
        sleep(9.5)
        no_canal_cutter_start.snap_device_position(0)
        no_canal_cutter_start.create()

script sc_ships_a():
    sail(0, [no_canal_cutter_01_a, no_canal_cutter_03_a, no_canal_cutter_04_a, no_canal_cutter_05_a, no_canal_cutter_06_a, no_canal_cutter_07_a, no_canal_cutter_08_a, no_canal_cutter_09_a])

script sc_ships_b():
    sail(1, [no_canal_cutter_01_b, no_canal_cutter_03_b, no_canal_cutter_04_b, no_canal_cutter_05_b, no_canal_cutter_06_b, no_canal_cutter_07_b, no_canal_cutter_08_b, no_canal_cutter_09_b])

script sc_ships_c():
    sail(2, [no_canal_cutter_01_c, no_canal_cutter_03_c, no_canal_cutter_04_c, no_canal_cutter_05_c, no_canal_cutter_06_c, no_canal_cutter_07_c, no_canal_cutter_08_c, no_canal_cutter_09_c])

script sc_ships_d():
    sail(3, [no_canal_cutter_01_d, no_canal_cutter_03_d, no_canal_cutter_04_d, no_canal_cutter_05_d, no_canal_cutter_06_d, no_canal_cutter_07_d, no_canal_cutter_08_d, no_canal_cutter_09_d])

# The ten that follow on one departure, after the seconds of the one run seen. The last two are on their own: the same four
# come again before they are gone.
def sail(party, ships):
    first = ships[0]
    third = ships[1]
    fourth = ships[2]
    fifth = ships[3]
    sixth = ships[4]
    seventh = ships[5]
    eighth = ships[6]
    ninth = ships[7]
    sleep(3)
    first.create()
    sleep(3)
    third.create()
    sleep(26)
    fourth.create()
    sleep(10.5)
    first.delete_object()
    sleep(3)
    third.delete_object()
    sleep(11.5)
    fifth.create()
    sleep(5)
    fourth.delete_object()
    sleep(17)
    sixth.create()
    sleep(7.5)
    fifth.delete_object()
    sleep(6.5)
    seventh.create()
    sleep(0.5)
    eighth.create()
    sleep(15.5)
    sixth.delete_object()
    sleep(4.5)
    ninth.create()
    sleep(9)
    seventh.delete_object()
    sleep(0.5)
    eighth.delete_object()
    sleep(2.5)
    if party == 0:
        sc_last_a.restart()
    elif party == 1:
        sc_last_b.restart()
    elif party == 2:
        sc_last_c.restart()
    else:
        sc_last_d.restart()
    sleep(17.5)
    ninth.delete_object()

script sc_last_a():
    land(no_canal_cutter_10_a, no_canal_cutter_11_a)

script sc_last_b():
    land(no_canal_cutter_10_b, no_canal_cutter_11_b)

script sc_last_c():
    land(no_canal_cutter_10_c, no_canal_cutter_11_c)

script sc_last_d():
    land(no_canal_cutter_10_d, no_canal_cutter_11_d)

def land(tenth, eleventh):
    tenth.create()
    sleep(25)
    eleventh.create()
    sleep(4.5)
    tenth.delete_object()
    sleep(32.5)
    eleventh.delete_object()

# The ferry through the gate: two ships in turn.
script sc_ferry():
    while true:
        aboard()
        no_canal_cutter_start_b_a.set_device_position(1)
        sc_ferry_a_gone.restart()
        sleep(27)
        no_canal_cutter_start_b_b.snap_device_position(0)
        no_canal_cutter_start_b_b.create()
        aboard()
        no_canal_cutter_start_b_b.set_device_position(1)
        sc_ferry_b_gone.restart()
        sleep(27)
        no_canal_cutter_start_b_a.snap_device_position(0)
        no_canal_cutter_start_b_a.create()

def aboard():
    sleep(3)
    sleep_until(pm_canal_cutter_start_b.test_any_inside(), 0.25)
    sleep(5)

script sc_ferry_a_gone():
    sleep(44)
    no_canal_cutter_start_b_a.delete_object()
    if not said:
        said = true
        feed.announce("0x9A768205")            # once, as the first ferry had gone; what the game does with it is not known

script sc_ferry_b_gone():
    sleep(44)
    no_canal_cutter_start_b_b.delete_object()

# The party sets foot on the deck in the middle.
script sc_retreat():
    sleep_until(pt_retreat.is_triggered(), 0.25)
    for sq in [sq_mid_acolytes_left, sq_mid_acolytes_right]:
        sq.set_task(3)
    sq_mid_shrieker.place()
    for sq in sq_mid_far_acolytes_hall:
        sq.set_task(7)
        sq.place()

script sc_cleaver_left():
    sleep_until(pt_canal_b_left_spawns.is_triggered(), 0.25)
    sq_mid_cleaver_left.set_task(9)
    sq_mid_cleaver_left.place()

script sc_cleaver_right():
    sleep_until(pt_canal_b_right_spawns.is_triggered(), 0.25)
    sq_mid_cleaver_right.set_task(9)
    sq_mid_cleaver_right.place()

# The gate stands open until the party comes near. From then on it is open while both plates in front of it are held, or
# both behind it. The passage beside it is open while the gate is not.
script sc_gate():
    sleep_until(pt_gate_control.is_triggered(), 0.25)
    gate(false)
    was = false
    met = false
    while true:
        front_left = plate(d_door_plate_front_left, pm_door_plate_front_left)
        front_right = plate(d_door_plate_front_right, pm_door_plate_front_right)
        back_left = plate(d_door_plate_back_left, pm_door_plate_back_left)
        back_right = plate(d_door_plate_back_right, pm_door_plate_back_right)
        held = (front_left and front_right) or (back_left and back_right)
        if held != was:
            was = held
            gate(held)
            if held and not met:
                met = true
                sc_met.wake()
        sleep(0.25)

def plate(light, monitor):
    if monitor.test_any_inside():
        light.set_device_position(0.1)
        return true
    light.set_device_position(0)
    return false

def gate(is_open):
    if is_open:
        d_canal_door.set_device_position(0)
        d_secret_door.set_device_position(1)
    else:
        d_canal_door.set_device_position(1)
        d_secret_door.set_device_position(0)

# The Hive that come to the ferry's dock once the gate has opened.
script sc_met():
    sleep(13)
    for spawner in [hive_spawner_mid_acolytes_1, hive_spawner_mid_acolytes_2]:
        spawner.hive_squad.set_task(5)
        spawner.spawn()
