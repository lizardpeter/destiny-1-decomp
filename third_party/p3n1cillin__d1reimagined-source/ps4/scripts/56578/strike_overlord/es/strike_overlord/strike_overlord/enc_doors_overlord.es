# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_overlord\strike_overlord\enc_doors_overlord.es
#
# The doors of the hold and the deck (bundle 0x02a9932b; its name was not found, so the file
# name is ours). The wall door is created open right after the hold objective is shown; the
# engine bay and hangar doors open right after the hall objective is shown; the deck door opens
# right after the deck objective is shown (capture). The three that open later are first ordered
# closed as the strike starts (ours). Device rows (type 22); the positions and their order are
# one run of the live capture's.

@activity_bundle(0x02A9932B)
device deck_door_device
device wall_door_device
device bay1_door_device
device hanger1_door_device

def place_group(squads):
    for sq in squads:
        sq.place()

def group_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

# Place a group and wait for it to be dead.
def fight(squads):
    place_group(squads)
    sleep_until(group_dead(squads))

def close_ways():
    bay1_door_device.set_device_position(0)
    hanger1_door_device.set_device_position(0)
    deck_door_device.set_device_position(0)

def open_wall():
    wall_door_device.set_device_position(1)

def open_bay():
    bay1_door_device.set_device_position(1)
    hanger1_door_device.set_device_position(1)

def open_deck():
    deck_door_device.set_device_position(1)
