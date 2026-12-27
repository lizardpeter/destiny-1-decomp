# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_pandora\strike_pandora\enc_cell_doors_pandora.es
#
# The cell's left door (bundle 0x916a0d4f; its name was not found, so the file name is ours).
# The capture opens it right after the cell's guard objective is shown. The right door of the
# bundle is not ordered (the capture does not show it). Device rows (type 22); the positions and
# their order are one run of the live capture's.

@activity_bundle(0x916A0D4F)
device cell_left_door_device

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
    cell_left_door_device.set_device_position(0)

def open_cell():
    cell_left_door_device.set_device_position(1)
