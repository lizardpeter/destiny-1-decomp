# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\venus_portal_1\venus_portal_1\enc_ruins_strike1.es
#
# The ruins' entrance: the Vex of the ledge, at its volume.

@activity_bundle("enc_ruins_strike1")
trigger_volume tv_ledge
player_trigger pt_ledge bind(tv_ledge)
squad sq_ruins_ledge01
squad sq_ruins_ledge02
squad sq_ruins_ledge03
squad sq_ruins_ledge04
objective obj_ruins_strike_entrance
venus_portal_1_rec_loot_venus_ruins_1 loot_venus_ruins_1
trigger_volume sv_strike_boss
trigger_group tg_strike_boss bind(sv_strike_boss)

def arm_squad(sq):
    sq.set_objective(obj_ruins_strike_entrance)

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

def begin_ledge():
    sc_ledge.wake()

script sc_ledge():
    pt_ledge.reset()
    sleep_until(pt_ledge.is_triggered())
    place_squads([sq_ruins_ledge01, sq_ruins_ledge02, sq_ruins_ledge03, sq_ruins_ledge04], [])

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_ruins_ledge01.area_entered()

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    loot_venus_ruins_1.dynamic_object_candy[0].create()
    loot_venus_ruins_1.dynamic_object_candy[10].create()
    loot_venus_ruins_1.dynamic_object_candy[11].create()
    loot_venus_ruins_1.dynamic_object_candy[12].create()
    loot_venus_ruins_1.dynamic_object_candy[1].create()
    loot_venus_ruins_1.dynamic_object_candy[2].create()
    loot_venus_ruins_1.dynamic_object_candy[3].create()
    loot_venus_ruins_1.dynamic_object_candy[4].create()
    loot_venus_ruins_1.dynamic_object_candy[5].create()
    loot_venus_ruins_1.dynamic_object_candy[6].create()
    loot_venus_ruins_1.dynamic_object_candy[7].create()
    loot_venus_ruins_1.dynamic_object_candy[8].create()
    loot_venus_ruins_1.dynamic_object_candy[9].create()

@startup()
script sc_area():
    make_area()

# volume switches as a recording of the original does them
def zones_boss():
    tg_strike_boss.activate()
