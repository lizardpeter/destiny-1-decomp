# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m6_reactor\act_moon_m6_reactor\enc_wisdom_m6.es
#
# The Hall of Wisdom: the encounter of phase_wisdom, in the bundle enc_wisdom_m6 (slice set 104).
# The hub's and ledge's dregs, the bridge anchor (with its knight), the neck's knight and
# troopers, the slope's dregs and the reactor's anchor, knight and troopers. Authored from the row
# names; the order is ours. The capture serves the slope's squads only during the stretch from
# Wisdom to the reactor, so the slope and the reactor squads are placed after the exit. The door
# (o_door) stands shut until the exit objective, as in one recording; the squads are pointed at
# the encounter's AI objective (obj_wisdom_m6). Not written: the kill volumes, the squad groups
# (the rows list no children) and the pt_wisdom trigger (no volume row).

@activity_bundle("enc_wisdom_m6")
trigger_volume tv_bridge
player_trigger pt_bridge bind(tv_bridge)
trigger_volume tv_neck
player_trigger pt_neck bind(tv_neck)
trigger_volume tv_reactor
player_trigger pt_reactor bind(tv_reactor)
squad_member sq_bridge_anchor__knight
squad sq_hub_dreg
squad sq_ledge_dreg_a
squad sq_ledge_dreg_b
objective obj_wisdom_m6
squad sq_bridge_anchor
squad sq_neck_trooper_a
squad sq_neck_trooper_b
squad sq_neck_knight
squad sq_slope_dreg_a
squad sq_slope_dreg_b
squad sq_slope_dreg_c
squad sq_reactor_knight
squad sq_reactor_trooper_a
squad sq_reactor_trooper_b
squad sq_reactor_trooper_c
squad sq_reactor_anchor
object o_door

def arm_squad(sq):
    sq.set_objective(obj_wisdom_m6)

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

# the door stands shut from the start of the phase; one run of the live capture shows it opening as the exit objective is announced
def shut_doors():
    o_door.create()

def open_doors():
    o_door.set_device_position(1)

def begin_way():
    place_squads([sq_hub_dreg, sq_ledge_dreg_a, sq_ledge_dreg_b], [])

# Each group at its own volume, on its own thread: no group waits for another's deaths, and
# nothing the mission waits on does either (ours; a party that runs on leaves them behind).
def watch_way():
    sc_bridge.wake()
    sc_neck.wake()
    sc_reactor.wake()

script sc_bridge():
    pt_bridge.reset()
    sleep_until(pt_bridge.is_triggered())
    arm_squad(sq_bridge_anchor)
    sq_bridge_anchor.set_task("0xB59BA6DE")  # ours (name match)
    sq_bridge_anchor.place()

script sc_neck():
    pt_neck.reset()
    sleep_until(pt_neck.is_triggered())
    place_squads([sq_neck_trooper_a, sq_neck_trooper_b, sq_neck_knight, sq_slope_dreg_a, sq_slope_dreg_b, sq_slope_dreg_c], [])

script sc_reactor():
    pt_reactor.reset()
    sleep_until(pt_reactor.is_triggered())
    place_squads([sq_reactor_trooper_a, sq_reactor_trooper_b, sq_reactor_trooper_c], [])
    arm_squad(sq_reactor_knight)
    sq_reactor_knight.set_task("0xAD74F9CF")  # ours (name match)
    sq_reactor_knight.place()
    arm_squad(sq_reactor_anchor)
    sq_reactor_anchor.set_task("0x7AA0FECB")  # ours (name match)
    sq_reactor_anchor.place()
