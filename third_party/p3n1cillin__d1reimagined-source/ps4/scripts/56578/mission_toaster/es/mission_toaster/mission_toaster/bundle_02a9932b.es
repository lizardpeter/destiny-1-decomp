# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_toaster\mission_toaster\bundle_02a9932b.es
#
# The doors of the hold: the bundle 0x02a9932b (no name found for it). Written: the breech, bay,
# two hangar and deck door devices, as one run of the live capture orders them. Not written: the
# wall and explore door devices and the explore doors: that run does not show them change.

@activity_bundle(0x02a9932b)
device breech_door_device
device bay1_door_device
device hanger1_door_device
device hanger2_door_device
device deck_door_device

def arm_squad(sq):
    pass

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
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

def open_hold():
    breech_door_device.set_device_position(1)
    bay1_door_device.set_device_position(1)
    hanger1_door_device.set_device_position(1)
    hanger2_door_device.set_device_position(1)

def rest_deck_door():
    deck_door_device.set_device_position(0)

def open_deck_door():
    deck_door_device.set_device_position(1)
