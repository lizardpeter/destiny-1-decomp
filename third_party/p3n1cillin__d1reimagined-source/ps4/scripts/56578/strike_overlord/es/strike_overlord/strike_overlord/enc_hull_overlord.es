# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_overlord\strike_overlord\enc_hull_overlord.es
#
# The hull and crux doors (bundle 0xf5e6b957; its name was not found, so the file name is ours).
# The capture opens the hull door right after the first fodder squad of the deck reports, and
# the crux door later, right after a performance squad of the deck reports. Our deck fight can
# be walked past, so the hull door is opened as the deck objective is shown and the crux door as
# the way to the crux is the objective (inferred: the earliest moments that shut nobody out).
# The command door of the bundle is not ordered (the capture does not show it). Device rows
# (type 22); the positions and their order are one run of the live capture's.

@activity_bundle(0xF5E6B957)
device crux_door_device
device hull_door_device
encounter_handle bundle_d1edbe7a  # recorded sequences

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
    crux_door_device.set_device_position(0)

def open_hull():
    hull_door_device.set_device_position(1)

def open_crux():
    crux_door_device.set_device_position(1)

# recorded sequences (tools/strike-gen/sequences.tsv)
@startup()
script seq_cue_1():
    sleep_until(crux_door_device.get_device_position() == 1)
    bundle_d1edbe7a.seq_hss_ovr_020_70.cue_start()
# end of recorded sequences
