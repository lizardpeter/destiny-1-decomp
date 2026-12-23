# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m4_dome_c\act_cosmo_m4_dome_c\enc_dome_a_m4.es
#
# The dome's upper level: the bundle enc_dome_a_m4 (slice set 64), served by one run of the live
# capture once slice 64 is entered. Written: the three Hive squads (sq_hive_upper01 to 03) and the
# Fallen front, back, sniper and anchor squads (sq_fallen_upper_front01, back01, sniper01,
# anchors01). Which objective they belong to is ours. Written besides: the gate (o_door01),
# created with device position 1 as the first phase starts (the 56578 reference notes' value; the
# reference does it at startup). The squads wait for the party at pm_players_domea_upper02. Not
# written: the other player monitor (pm_players_domea_upper01), the squad groups and what places
# any of them (trigger firing is never on the wire).

@activity_bundle("enc_dome_a_m4")
object o_door01
player_monitor pm_players_domea_upper02
objective obj_dome_a_hive_m4
objective obj_dome_a_fallen_m4
squad sq_hive_upper01
squad sq_hive_upper02
squad sq_hive_upper03
squad sq_fallen_upper_front01
squad sq_fallen_upper_back01
squad sq_fallen_upper_sniper01
squad sq_fallen_upper_anchors01

def place_group(squads):
    for sq in squads:
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

def arrays_dead(groups):
    for group in groups:
        for sq in group:
            if sq.alive_count() > 0:
                return false
    return true

def squads_dead(squads, groups):
    return group_dead(squads) and arrays_dead(groups)

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

# The gate opens as the mission starts, with nothing to wait for (the 56578 reference notes' value, 1). Each side's squads are pointed at
# their own AI objective there and then; the upper floor's squads are tasked before they are placed (a placed squad without a task stands where
# it spawned).
def open_gate():
    sq_fallen_upper_anchors01.set_objective(obj_dome_a_fallen_m4)
    sq_fallen_upper_back01.set_objective(obj_dome_a_fallen_m4)
    sq_fallen_upper_front01.set_objective(obj_dome_a_fallen_m4)
    sq_fallen_upper_sniper01.set_objective(obj_dome_a_fallen_m4)
    sq_hive_upper01.set_objective(obj_dome_a_hive_m4)
    sq_hive_upper02.set_objective(obj_dome_a_hive_m4)
    sq_hive_upper03.set_objective(obj_dome_a_hive_m4)
    o_door01.create()
    o_door01.set_device_position(1)

def begin_upper():
    run_upper_floor.wake()

script run_upper_floor():
    sleep_until(pm_players_domea_upper02.was_entered())
    sq_hive_upper01.set_task("0x185D6C4D")
    sq_hive_upper02.set_task("0x2B7C851F")
    sq_fallen_upper_front01.set_task("0xA422EB12")
    sq_fallen_upper_back01.set_task("0x2B7C851A")
    sq_fallen_upper_sniper01.set_task("0x2B7C851E")
    sq_fallen_upper_anchors01.set_task("0xE52F741B")
    sq_hive_upper01.place()
    sq_hive_upper02.place()
    sq_fallen_upper_front01.place()
    sq_fallen_upper_back01.place()
    sq_fallen_upper_sniper01.place()
    sq_fallen_upper_anchors01.place()
    sq_hive_upper03.set_task("0x2B7C8513")
    sleep(17)
    sq_fallen_upper_front01.set_task("0x2B7C851F")
    sq_hive_upper03.set_task("0x2B7C8513")
    sq_hive_upper03.place()
    sq_hive_upper01.set_task("0xA422EB12")
    sq_hive_upper02.set_task("0xA422EB12")
    sq_hive_upper03.set_task("0xA422EB12")
    sleep(21)
    sq_fallen_upper_front01.set_task("0xE52F741B")
    sq_fallen_upper_back01.set_task("0xE52F741B")
    sq_fallen_upper_sniper01.set_task("0xE52F741B")
