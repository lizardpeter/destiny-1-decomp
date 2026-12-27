# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_traps.es
#
# The Transept: the encounter of traps_phase, in bundle 1994771607
# (fnv1("raid_epiphany_traps")). Nobody fights here. Along the wall lie the ram rods: they
# stand drawn in from the start, one group behind each trigger, and whoever steps into it is
# pushed off a moment later. The rods of a group come out one after another, each stays out for
# some seconds, and the trigger is armed again with the first of them back.
#   pt_start_ram_rod_a    no_ram_rod_a
#   pt_start_ram_rod_b    no_ram_rod_b_a, _b, _c
#   pt_start_ram_rod_c    no_ram_rod_c_a, _b, _c
#   pt_start_ram_rod_d    no_ram_rod_d_a .. _d
#   pt_start_notch_boss   o_notch_boss
# Three lures stand on the way; as somebody comes near one its device goes, and the lure soon
# after. Three plates (pm_ziggurat_*) each hold a pair of o_platform up while somebody is on them.
#
# The seconds and the positions are open values, from one run of the original (one run is an
# example). In it nobody came by group c, the second and the third plate, the secret platforms
# (o_secret_platform, o_secret_ram_rod, o_secret_door) or the slam dunk behind that door: the
# rods of c and the other plates are written like those that were used, the secret things stand
# as they stood and nothing more is written for them. pm_spine is reported and nothing followed.

@activity_bundle(0x76E5CC97)
object no_ram_rod_a
object no_ram_rod_b_a
object no_ram_rod_b_b
object no_ram_rod_b_c
object no_ram_rod_c_a
object no_ram_rod_c_b
object no_ram_rod_c_c
object no_ram_rod_d_a
object no_ram_rod_d_b
object no_ram_rod_d_c
object no_ram_rod_d_d
object o_notch_boss
player_trigger pt_start_ram_rod_a
player_trigger pt_start_ram_rod_b
player_trigger pt_start_ram_rod_c
player_trigger pt_start_ram_rod_d
player_trigger pt_start_notch_boss
object lure_0                              # (rows o_lure[0] to [2]: Oryx has an o_lure of his own, and the name alone would find that one)
object lure_1
object lure_2
static_array<device, 3> d_lure
static_array<player_trigger, 3> pt_lure
static_array<object, 6> o_platform
static_array<device, 3> d_ziggurat
player_monitor pm_ziggurat_0
player_monitor pm_ziggurat_1
player_monitor pm_ziggurat_2
static_array<object, 6> o_secret_platform
object o_secret_ram_rod
object o_secret_door

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return o_notch_boss.area_entered()

def begin():
    lure_0.import_only_bind_row("0x76E5CC97", "o_lure[0]")
    lure_1.import_only_bind_row("0x76E5CC97", "o_lure[1]")
    lure_2.import_only_bind_row("0x76E5CC97", "o_lure[2]")
    for thing in [no_ram_rod_a, no_ram_rod_b_a, no_ram_rod_b_b, no_ram_rod_b_c, no_ram_rod_c_a, no_ram_rod_c_b, no_ram_rod_c_c,
                  no_ram_rod_d_a, no_ram_rod_d_b, no_ram_rod_d_c, no_ram_rod_d_d, o_notch_boss, o_secret_ram_rod, o_secret_door]:
        thing.create()
        thing.set_device_position(0)
    for i in range(0, 6):
        o_secret_platform[i].create()
        o_secret_platform[i].set_device_position(0)
    for thing in [lure_0, lure_1, lure_2]:
        thing.create()
    for i in range(0, 3):
        d_ziggurat[i].set_device_position(0)
    for routine in [sc_lure_0, sc_lure_1, sc_lure_2, sc_rods_a, sc_rods_b, sc_rods_c, sc_rods_d, sc_notch_boss,
                    sc_plate_0, sc_plate_1, sc_plate_2]:
        routine.wake()

def stop_all():
    for routine in [sc_lure_0, sc_lure_1, sc_lure_2, sc_rods_a, sc_rods_b, sc_rods_c, sc_rods_d, sc_notch_boss,
                    sc_plate_0, sc_plate_1, sc_plate_2]:
        routine.kill()

# --- The lures ---

def lure(i, thing):
    sleep_until(pt_lure[i].is_triggered(), 0.25)
    d_lure[i].set_device_position(1)
    sleep(3.5)
    thing.delete_object()

script sc_lure_0():
    lure(0, lure_0)

script sc_lure_1():
    lure(1, lure_1)

script sc_lure_2():
    lure(2, lure_2)

# --- The ram rods ---

# What a group does once somebody is in its trigger: rod after rod out a second apart, each one
# back six seconds after it came, and the trigger armed again as soon as the first is back.
def rods(trigger, group, n):
    trigger.reset()
    while true:
        sleep_until(trigger.tripped_by() != "", 0.1)
        for i in range(0, n):
            group[i].set_device_position(1)
            sleep(1)
        sleep(6 - n)
        for i in range(0, n):
            group[i].set_device_position(0)
            if i == 0:
                trigger.reset()
            if i < n - 1:
                sleep(1)

script sc_rods_a():
    rods(pt_start_ram_rod_a, [no_ram_rod_a], 1)

script sc_rods_b():
    rods(pt_start_ram_rod_b, [no_ram_rod_b_a, no_ram_rod_b_b, no_ram_rod_b_c], 3)

script sc_rods_c():
    rods(pt_start_ram_rod_c, [no_ram_rod_c_a, no_ram_rod_c_b, no_ram_rod_c_c], 3)

script sc_rods_d():
    rods(pt_start_ram_rod_d, [no_ram_rod_d_a, no_ram_rod_d_b, no_ram_rod_d_c, no_ram_rod_d_d], 4)

script sc_notch_boss():
    rods(pt_start_notch_boss, [o_notch_boss], 1)

# --- The plates ---

# The two platforms of a plate stand while somebody is on it: the second a moment after the first,
# up and down.
def plate(i, monitor):
    while true:
        sleep_until(monitor.test_any_inside(), 0.25)
        d_ziggurat[i].set_device_position(0.1)
        o_platform[2 * i].create()
        o_platform[2 * i].set_device_position(1)
        sleep(1)
        o_platform[2 * i + 1].create()
        o_platform[2 * i + 1].set_device_position(1)
        sleep_until(not monitor.test_any_inside(), 0.25)
        d_ziggurat[i].set_device_position(0)
        o_platform[2 * i].set_device_position(0)
        sleep(0.9)
        o_platform[2 * i].delete_object()
        o_platform[2 * i + 1].set_device_position(0)
        sleep(1)
        o_platform[2 * i + 1].delete_object()

script sc_plate_0():
    plate(0, pm_ziggurat_0)

script sc_plate_1():
    plate(1, pm_ziggurat_1)

script sc_plate_2():
    plate(2, pm_ziggurat_2)
