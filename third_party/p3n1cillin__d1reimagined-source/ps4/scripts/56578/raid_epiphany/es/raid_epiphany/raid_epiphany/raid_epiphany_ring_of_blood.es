# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_ring_of_blood.es
#
# Hall of Souls: the encounter of ring_of_blood_phase, in bundle 1450980080
# (fnv1("raid_epiphany_ring_of_blood")). Six statues stand on the court's steps, and
# each wants two Relics, one from the hall on the left and one from the ring on the
# right, brought within its time (raid_epiphany_statue_lock). With all six humming
# the floor of the court goes out, the Portal opens, its guards come through, and
# the party can follow it to the chest behind.
#
# Taking a Relic brings the Taken. The Acolytes about the place vanish, blights open,
# and out of them come Phalanxes in both ways back (from the second statue on), two
# Centurions and four Acolytes at the statues, and from the third statue on four
# more Phalanxes in the hall. The Acolytes put down Eyes. Barriers close the
# statues' steps and both ways; they can be shot down, and where the first one falls
# the next ones rise.
#
# From the rows: the squads with their places, the objective's tasks (each a place),
# the statues, blights, barriers and the floor. From one run of the original (one run
# is an example): the order, the seconds and the numbers of bodies, all open values
# here. sq_bridge_interference[0] had no task there; ours is the mirror of the other
# side's. Not written, for that run did without them: the Captains ([2] and [3] of
# each), sq_constant_interference, sq_statue_stair_guards, sq_statue_anchors,
# sq_statue_summon, be_central[1] and sq_hallway_anchors[1]. Reading the way a statue
# runs out of time as one statue back is the community's (Destinypedia, unverified).

@activity_bundle(0x567C32F0)
objective obj_ring_of_blood_lock_phase
@member_counts([{acolytes: 4}])
static_array<squad, 1> sq_ambient_hallway_fodder
@member_counts([{acolytes: 4}])
static_array<squad, 1> sq_ambient_circle_fodder
static_array<squad, 2> sq_statue_defenders
static_array<squad, 2> sq_statue_fodder
@member_counts([{0xAA61A9D1: 2}, {0xAA61A9D1: 2}, {0x85D1860E: 1}, {0x85D1860E: 1}])
static_array<squad, 4> sq_bridge_interference
@member_counts([{0xAA61A9D1: 2}, {0xAA61A9D1: 2}, {0x85D1860E: 1}, {0x85D1860E: 1}])
static_array<squad, 4> sq_leap_of_faith_interference
@member_counts([{0xAA61A9D1: 4}, {0xAA61A9D1: 4}, {0x85D1860E: 1}, {0x85D1860E: 1}])
static_array<squad, 4> sq_hallway_anchors
@member_counts({turrets: 4})
squad sq_statue_turret
squad visage                   # row sq_visage[0]: another bundle has a squad of that name with no number
performance visage_performance # row p_visage_machine[0], for the same reason
squad sq_portal_defenders_1
squad sq_portal_defenders_2
squad sq_portal_defenders_anchors
static_array<raid_epiphany_statue_lock, 6> epiphany_statue_lock
raid_epiphany_fire_floor fire_floor
static_array<raid_epiphany_blight, 2> be_sideroom
static_array<raid_epiphany_blight, 2> be_bridge
static_array<raid_epiphany_blight, 2> be_central
raid_epiphany_blight be_statues
object_filter of_statue_feedback
hop_on ho_statue_feedback
incident_listener feed
object no_enc_start
object o_hallway_door_end
object o_circle_door_end
object o_taken_area_fx
object o_statue_barrier
static_array<object, 2> o_hallway_start_barriers
static_array<object, 2> o_hallway_end_barriers
raid_epiphany_gateway gateway
object teleporter_source
object teleporter_source_extension
static_array<object, 6> teleporter_destination
raid_epiphany_chest chest_reward
int statue = 0                 # the one the party is at; those before it hum
bool portal_open = false

# As the party finds the place. The first statue's Relics lie out from the start.
@startup()
script ss_ring_of_blood():
    visage.import_only_bind_row("0x567C32F0", "sq_visage[0]")
    visage_performance.import_only_bind_row("0x567C32F0", "p_visage_machine[0]")
    for squads in [sq_ambient_hallway_fodder, sq_ambient_circle_fodder, sq_statue_defenders, sq_statue_fodder]:
        for sq in squads:
            sq.set_objective(obj_ring_of_blood_lock_phase)
    for i in range(0, 2):
        for sq in [sq_bridge_interference[i], sq_leap_of_faith_interference[i], sq_hallway_anchors[i]]:
            sq.set_objective(obj_ring_of_blood_lock_phase)
            sq.activate_temperament("0x61FF1F93")
    for sq in [sq_portal_defenders_1, sq_portal_defenders_2, sq_portal_defenders_anchors]:
        sq.set_objective(obj_ring_of_blood_lock_phase)
    no_enc_start.create()
    o_hallway_door_end.create()
    o_circle_door_end.create()
    o_taken_area_fx.create()
    for destination in teleporter_destination:
        destination.create()
    fire_floor.burn()
    gateway.close()
    epiphany_statue_lock[0].raise_relics(0, 1)

def begin():
    sc_hall.wake()

def cleared():
    return portal_open

script sc_hall():
    sleep(5)
    # The game's own effect for everybody in the hall: it holds the words and the sounds of what happens to the statues.
    of_statue_feedback.add_all_players()
    ho_statue_feedback.set_filter(of_statue_feedback)
    ambient(15, 13)
    while statue < 6:
        if not epiphany_statue_lock[statue].stands():
            next_statue()
        sleep_until(epiphany_statue_lock[statue].is_taken(), 0.1)
        if statue == 0:
            feed.announce("0xEEF3BA41")
        sc_taken.restart()
        sc_barriers.restart()
        sc_anchors.restart()
        sc_eyes.restart()
        sleep_until(epiphany_statue_lock[statue].is_over(), 0.1)
        quiet()
        if epiphany_statue_lock[statue].is_lit():
            statue = statue + 1
        elif statue > 0:
            statue = statue - 1
            epiphany_statue_lock[statue].go_dark()
        sleep(1)
    sc_portal.wake()

# The Relics of the next statue: a spot on the left and one on the right, either of them first. The first statue has one of each.
def next_statue():
    feed.announce("0xEEF3BA41")
    left = 0
    right = 1
    if statue > 0:
        left = 2 * mathlib.random_int_inclusive(0, 1)
        right = 1 + 2 * mathlib.random_int_inclusive(0, 1)
    if mathlib.random_int_inclusive(0, 1) == 0:
        epiphany_statue_lock[statue].raise_relics(left, right)
    else:
        epiphany_statue_lock[statue].raise_relics(right, left)
    sc_ambient.restart()

script sc_ambient():
    sleep(3)
    if statue == 1:
        for sq in [sq_ambient_circle_fodder[0], sq_ambient_hallway_fodder[0]]:
            sq.activate_temperament("0x61FF1F93")
            sq.activate_temperament("temper_always_move")
        ambient(14, 12)
    else:
        ambient(15, 13)

# Acolytes about the ring and the hall.
def ambient(ring, hall):
    sq_ambient_circle_fodder[0].set_task(ring)
    sq_ambient_hallway_fodder[0].set_task(hall)
    for sq in [sq_ambient_circle_fodder[0], sq_ambient_hallway_fodder[0]]:
        sq.deactivate_temperament("temper_despawn")
        sq.respawn()

# What follows on the first Relic of a statue.
script sc_taken():
    sc_ambient.kill()
    for sq in [sq_ambient_circle_fodder[0], sq_ambient_hallway_fodder[0]]:
        sq.deactivate_temperament("0x61FF1F93")
        sq.deactivate_temperament("temper_always_move")
        sq.activate_temperament("temper_despawn")
    sq_ambient_circle_fodder[0].set_task(15)
    sq_ambient_hallway_fodder[0].set_task(13)
    for sq in sq_statue_fodder:
        sq.deactivate_temperament("temper_always_move")
    o_taken_area_fx.set_device_position(darkness())
    if statue == 0:
        visage.respawn()
        visage_performance.start_performance("0x2BA0A4BA", "0x2BFE9F0E")
    else:
        for i in range(0, 2):
            be_sideroom[i].open()
            be_bridge[i].open()
    sleep(1)
    be_statues.open()
    sleep(3)
    ways = [sq_bridge_interference[0], sq_bridge_interference[1], sq_leap_of_faith_interference[0], sq_leap_of_faith_interference[1]]
    if statue > 0:
        sq_bridge_interference[0].set_task(16)
        sq_bridge_interference[1].set_task(17)
        sq_leap_of_faith_interference[0].set_task(18)
        sq_leap_of_faith_interference[1].set_task(19)
        for sq in ways:
            out_of_a_blight(sq)
    sleep(1)
    for sq in sq_statue_defenders:
        sq.set_task(3)
        out_of_a_blight(sq)
    for sq in sq_statue_fodder:
        out_of_a_blight(sq)
    sleep(1)
    if statue > 0:
        for sq in ways:
            sq.deactivate_temperament("temper_blight_spawn")
    sleep(1)
    for i in range(0, 2):
        sq_statue_defenders[i].deactivate_temperament("temper_blight_spawn")
        sq_statue_fodder[i].deactivate_temperament("temper_blight_spawn")
    sleep(1)
    for i in range(0, 2):
        if statue > 0:
            sq_statue_fodder[i].activate_temperament("temper_always_move")
            sq_statue_fodder[i].set_task(i)
        else:
            sq_statue_fodder[i].set_task(3)

def out_of_a_blight(sq):
    sq.activate_temperament("temper_blight_spawn")
    sq.respawn()

# How dark it gets, statue by statue.
def darkness():
    if statue == 0:
        return 0.1
    if statue == 1:
        return 0.2
    if statue == 2:
        return 0.3
    if statue == 3:
        return 0.4
    if statue == 4:
        return 0.8
    return 1

script sc_barriers():
    sleep(0.5)
    raise_barrier(o_statue_barrier)
    if statue > 0:
        for barrier in o_hallway_start_barriers:
            raise_barrier(barrier)
        sleep_until(not (o_hallway_start_barriers[0].is_alive() and o_hallway_start_barriers[1].is_alive()), 0.25)
        for barrier in o_hallway_end_barriers:
            raise_barrier(barrier)

def raise_barrier(barrier):
    barrier.create()
    barrier.set_device_position(1)

# Four more in the hall, from the third statue on.
script sc_anchors():
    if statue < 2:
        return
    sq = sq_hallway_anchors[0]
    sleep(mathlib.random_int_inclusive(10, 12))
    be_central[0].open()
    sleep(4)
    sq.activate_temperament("temper_always_move")
    if statue == 2:
        sq.set_task(8)
    else:
        sq.set_task(9)
    out_of_a_blight(sq)
    sleep(2)
    sq.deactivate_temperament("temper_blight_spawn")

# The Acolytes at the statues put down Eyes: one squad as soon as it stands, the other five seconds later.
script sc_eyes():
    if statue == 0:
        return
    if statue > 1:
        sleep(6)
        put_down_eyes(sq_statue_fodder[0])
        sleep(5)
        put_down_eyes(sq_statue_fodder[1])
    else:
        sleep(11)
        put_down_eyes(sq_statue_fodder[0])

def put_down_eyes(sq):
    if sq.alive_count() > 0:
        sq.drop_squad(sq_statue_turret)

# The statue is done with, one way or the other.
def quiet():
    sc_barriers.kill()
    sc_anchors.kill()
    sc_eyes.kill()
    for i in range(0, 2):
        be_sideroom[i].shut()
        be_bridge[i].shut()
        o_hallway_start_barriers[i].delete_object()
        o_hallway_end_barriers[i].delete_object()
    be_central[0].shut()
    be_statues.shut()
    o_statue_barrier.delete_object()
    o_taken_area_fx.set_device_position(0)

script sc_portal():
    sleep(1)
    fire_floor.go_out()
    sleep(4)
    fire_floor.clear_away()
    feed.announce("0x9AF9AD51")
    sleep(1)
    gateway.open()
    chest_reward.reveal()
    feed.announce("0xA346AC1F")                # "The Portal is open"
    sleep(2)
    for sq in [sq_portal_defenders_1, sq_portal_defenders_2, sq_portal_defenders_anchors]:
        sq.set_task(4)
    for i in range(0, 4):
        sq_portal_defenders_1.reinforce(1)
        sq_portal_defenders_2.reinforce(1)
        if i < 2:
            sq_portal_defenders_anchors.reinforce(1)
        sleep(0.5)
    sleep(1)
    for sq in [sq_portal_defenders_1, sq_portal_defenders_2, sq_portal_defenders_anchors]:
        sq.set_task(5)
    sleep(1)
    teleporter_source.create()
    teleporter_source_extension.create()
    portal_open = true
