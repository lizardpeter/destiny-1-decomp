# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_topknot\mission_topknot\bundle_efe9269e.es
#
# The shroud door: the bundle 0xefe9269e (slice set 128; no name found for it). Written: the three
# door minions one run of the live capture shows change after the party enters slice 128. The five
# bridge objects are ordered as that run orders them. Not written: the door defenders, the Taken
# effect object, the shroud objective and the triggers: one run of the live capture does not show
# them change and what places them is not in the rows.

@activity_bundle(0xefe9269e)
object bridge00
object bridge01
object bridge02
object bridge03
object bridge04
squad door_minion1_squad
squad door_minion2_squad
squad door_minion3_squad
objective shroud_door_objective

def arm_squad(sq):
    sq.set_objective(shroud_door_objective)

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

def place_door():
    place_squads([door_minion1_squad, door_minion2_squad, door_minion3_squad], [])

def raise_bridge():
    sc_bridge.wake()

# One after another, about half a second apart, as one run of the live capture has them.
script sc_bridge():
    bridge00.set_device_position(1)
    sleep(0.5)
    bridge01.set_device_position(1)
    sleep(0.5)
    bridge02.set_device_position(1)
    sleep(0.5)
    bridge03.set_device_position(1)
    sleep(0.5)
    bridge04.set_device_position(1)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    bridge00.create()
    bridge01.create()
    bridge02.create()
    bridge03.create()
    bridge04.create()

@startup()
script sc_area():
    make_area()
