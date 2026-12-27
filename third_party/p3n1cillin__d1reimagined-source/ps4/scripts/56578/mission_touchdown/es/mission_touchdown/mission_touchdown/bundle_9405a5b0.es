# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_touchdown\mission_touchdown\bundle_9405a5b0.es
#
# The caves: the encounter of phase_touchdown_infiltrate_shroud, in the bundle 0x9405a5b0 (no name
# found for it). Written (the 56578 reference notes' values and order): the cave and hall squads
# that come at the shroud trigger, with their tasks, the two lures with their triggers, the lures'
# devices and the six bridges. Not written: the Taken effect, the other cave, exterior and hall
# squads, the monitors. Authored from the row names.

@activity_bundle(0x9405a5b0)
bool placed_cave2_h1_squad = false
bool placed_hall1_h1_squad = false
objective infiltrate_objective
squad cave2_h1_squad
squad hall1_h1_squad
object hall_lure
object chasm_lure
device bridge00_device
device bridge01_device
device bridge02_device
device bridge03_device
device bridge04_device
device bridge05_device
device hall_lure_device
device chasm_lure_device
player_trigger shroud_trigger
player_trigger hall_kickoff_trigger
player_trigger hall_fallback_trigger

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

# A squad down by n of its size (ours: counted only once the client reported it alive).
def thinned(sq, size, n):
    return sq.was_reported_alive() and sq.alive_count() <= size - n

# The cave and hall squads wait for the shroud trigger, each with its task, and the lures stand while the party crosses the hall (lanes of beats, see
# beats.mjs; the 56578 reference notes' values).
def place_caves():
    bridge00_device.set_device_position(1)
    bridge01_device.set_device_position(1)
    bridge02_device.set_device_position(1)
    bridge03_device.set_device_position(1)
    bridge04_device.set_device_position(1)
    bridge05_device.set_device_position(1)
    cave2_h1_squad.set_objective(infiltrate_objective)
    lane_shroud.wake()
    lane_lures.wake()

script lane_shroud():
    shroud_trigger.reset()
    sleep_until(shroud_trigger.is_triggered())
    cave2_h1_squad.set_task("0x88697CA4")
    cave2_h1_squad.place()
    placed_cave2_h1_squad = true
    placed_hall1_h1_squad = true

script lane_lures():
    hall_lure.create()
    hall_kickoff_trigger.reset()
    sleep_until(hall_kickoff_trigger.is_triggered())
    hall_lure_device.set_device_position(1)
    chasm_lure.create()
    sleep(2)
    hall_lure.delete_object()
    hall_fallback_trigger.reset()
    sleep_until(hall_fallback_trigger.is_triggered())
    chasm_lure_device.set_device_position(1)
    sleep(4)
    chasm_lure.delete_object()
