# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_overlord\strike_overlord\enc_bow_overlord.es
#
# The ship's bow door (bundle 0x3fb99687; its name was not found, so the file name is ours). The
# capture creates it open, before anything the party does, so it is ordered open as the strike
# starts (that it is the start is inferred). Device rows (type 22); the positions and their
# order are one run of the live capture's.

@activity_bundle(0x3FB99687)
device bow_door_device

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

def open_bow():
    bow_door_device.set_device_position(1)
