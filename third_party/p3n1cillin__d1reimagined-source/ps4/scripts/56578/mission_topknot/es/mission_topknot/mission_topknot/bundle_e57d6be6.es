# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_topknot\mission_topknot\bundle_e57d6be6.es
#
# The tower arena's doors: the bundle 0xe57d6be6 (no name found for it). Written: the arena door
# device and the tower gateway prefab's device row. Not written: the cell door and the gateway
# objects: one run of the live capture does not show them ordered as doors.

@activity_bundle(0xe57d6be6)
device tower_arena_door_device
mission_topknot_gate tower_gateway
object tower_gateway1_destination
object tower_gateway2_destination
object tower_gateway3_destination
object tower_gateway_source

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

def open_arena_door():
    tower_arena_door_device.set_device_position(1)

def rest_gateway():
    tower_gateway.move(0)

def open_gateway():
    tower_gateway.move(1)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    tower_gateway.gateway_object.create()
    tower_gateway1_destination.create()
    tower_gateway2_destination.create()
    tower_gateway3_destination.create()
    tower_gateway_source.create()

@startup()
script sc_area():
    make_area()
