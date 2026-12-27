# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_pandora\strike_pandora\enc_gates_pandora.es
#
# The catacomb gate and the tower door (bundle 0x92fe2532; its name was not found, so the file
# name is ours). The capture creates the gate open right after the block objective is shown. It
# opens the tower door to 0.65 as the party walks up to it; our script opens it as the way to
# the tower is the objective (inferred: the capture's monitor at the door is not used here). One
# run of the live capture shuts it again about ten seconds later; not written, so that nobody is
# shut out. Device rows (type 22); the positions and their order are one run of the live
# capture's.

@activity_bundle(0x92FE2532)
device tower_door_device
device catacomb_gate_device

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
    tower_door_device.set_device_position(0)

def open_gate():
    catacomb_gate_device.set_device_position(1)

def open_tower():
    tower_door_device.set_device_position(0.65)
