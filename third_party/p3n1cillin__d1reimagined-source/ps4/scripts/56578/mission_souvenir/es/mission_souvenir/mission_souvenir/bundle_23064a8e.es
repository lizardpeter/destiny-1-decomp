# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_souvenir\mission_souvenir\bundle_23064a8e.es
#
# The abyss: the bundle 0x23064a8e (slice set 0; no name found for it). Written: the bridge and
# door devices and the sixteen checkpoints' triggers. Not written: eris_squad and its member, the
# invisibility hop-on, the Eris state machine, the player filter, and the kill and Eris volumes.

@activity_bundle(0x23064a8e)
device bridge_device
device door_device
static_array<mission_souvenir_checkpoint, 16> checkpoints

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

# Position 0 first, position 1 in a later update, as one run of the live capture has them.
def close_ways():
    bridge_device.set_device_position(0)
    door_device.set_device_position(0)

def open_door():
    door_device.set_device_position(1)

def raise_bridge():
    bridge_device.set_device_position(1)

def arm_checkpoints():
    for point in checkpoints:
        point.arm()
