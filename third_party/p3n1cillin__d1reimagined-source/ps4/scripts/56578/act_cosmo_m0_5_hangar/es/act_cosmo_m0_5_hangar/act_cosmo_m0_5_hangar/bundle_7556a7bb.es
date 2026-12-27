# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m0_5_hangar\act_cosmo_m0_5_hangar\bundle_7556a7bb.es
#
# The two hangar ambient squads that change in the live capture. They use the bundle's own AI
# objective. The remaining ambient squads and fallback trigger are outside this encounter.

@activity_bundle(0x7556a7bb)
bool sq_amb_fallen_north_2_cleared = false
bool never_sq_amb_fallen_north_2 = false
bool placed_sq_amb_fallen_north_2 = false
bool sq_amb_fallen_south_1_cleared = false
bool never_sq_amb_fallen_south_1 = false
bool placed_sq_amb_fallen_south_1 = false
objective obj_hangar_amb_fallen
squad sq_amb_fallen_north_2
squad sq_amb_fallen_south_1
int gen_sq_amb_fallen_north_2 = 0
int gen_sq_amb_fallen_south_1 = 0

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

def place_ambient():
    sq_amb_fallen_north_2_cleared = false
    never_sq_amb_fallen_north_2 = false
    gen_sq_amb_fallen_north_2 = gen_sq_amb_fallen_north_2 + 1
    placed_sq_amb_fallen_north_2 = true
    sq_amb_fallen_north_2.set_objective(obj_hangar_amb_fallen)
    sq_amb_fallen_north_2.place()
    watch_never_sq_amb_fallen_north_2.wake()
    watch_sq_amb_fallen_north_2.wake()
    sq_amb_fallen_south_1_cleared = false
    never_sq_amb_fallen_south_1 = false
    gen_sq_amb_fallen_south_1 = gen_sq_amb_fallen_south_1 + 1
    placed_sq_amb_fallen_south_1 = true
    sq_amb_fallen_south_1.set_objective(obj_hangar_amb_fallen)
    sq_amb_fallen_south_1.place()
    watch_never_sq_amb_fallen_south_1.wake()
    watch_sq_amb_fallen_south_1.wake()

# Called as the hangar phase starts (and again when a hard wipe starts it over): the squads are not placed any more, so no carry-on clock runs for them.
def reset_ambient_waits():
    never_sq_amb_fallen_north_2 = false
    gen_sq_amb_fallen_north_2 = gen_sq_amb_fallen_north_2 + 1
    placed_sq_amb_fallen_north_2 = false
    never_sq_amb_fallen_south_1 = false
    gen_sq_amb_fallen_south_1 = gen_sq_amb_fallen_south_1 + 1
    placed_sq_amb_fallen_south_1 = false

def ambient_cleared():
    return sq_amb_fallen_north_2_cleared and sq_amb_fallen_south_1_cleared

# Stand-ins (ours; which actor/what completes this is not in our data). A squad is gone only after the client reported it alive
# (was_reported_alive(): a count above 0 for this placement; the placed roster does not count, and a 0 reported before the squad spawned is not a kill).
# Then it is gone when credited kills took alive_count() to 0, or when the client's own raw count reads 0, and either has held for 3 s (a squad that
# spawns in stages dips to 0 on the way: a count above 0 in that time starts the hold again; the host's alive_count() also follows the client's report,
# so a 0 alone cannot be told from a kill and both wait out the hold). A squad the client reported alive has no cap, for good.
# A squad the client has not reported alive 60 s after ITS placement is carried on: the wait ends with a script line naming it and returns 1;
# a squad reported 0 only (never above 0) counts as not reported alive. The 60 s are counted by a watcher thread per squad that is tied to the
# placement (see below), so a hard wipe and a new placement start them again. A boss is never carried on: it holds the mission and the
# log script names what it waits on every 60 s. sleep_until_gone_<squad>() returns 0 when the squad fell, 1 when it was carried on.
def squad_fell(sq):
    return sq.was_reported_alive() and (sq.alive_count() == 0 or sq.count_at_firing_area() == 0)

script watch_sq_amb_fallen_north_2():
    log_sq_amb_fallen_north_2.wake()
    while true:
        while not placed_sq_amb_fallen_north_2:
            sleep_until(placed_sq_amb_fallen_north_2)
        rc = sleep_until_gone_sq_amb_fallen_north_2()
        sq_amb_fallen_north_2_cleared = true
        done = gen_sq_amb_fallen_north_2
        while gen_sq_amb_fallen_north_2 == done:
            sleep_until(gen_sq_amb_fallen_north_2 != done)

def sleep_until_gone_sq_amb_fallen_north_2():
    while true:
        mine = gen_sq_amb_fallen_north_2
        while not (sq_amb_fallen_north_2.was_reported_alive() or never_sq_amb_fallen_north_2) and gen_sq_amb_fallen_north_2 == mine:
            sleep_until(sq_amb_fallen_north_2.was_reported_alive() or never_sq_amb_fallen_north_2 or gen_sq_amb_fallen_north_2 != mine)
        if gen_sq_amb_fallen_north_2 == mine:
            if not sq_amb_fallen_north_2.was_reported_alive():
                print("restoration: the client never reported sq_amb_fallen_north_2 alive within 60 s of placing it, carrying on")
                return 1
            print("restoration: sq_amb_fallen_north_2 was reported alive, waiting for it to fall")
            while gen_sq_amb_fallen_north_2 == mine:
                sleep_until(squad_fell(sq_amb_fallen_north_2) or gen_sq_amb_fallen_north_2 != mine)
                if gen_sq_amb_fallen_north_2 == mine:
                    sleep_until_timeout(not squad_fell(sq_amb_fallen_north_2) or gen_sq_amb_fallen_north_2 != mine, 3)
                    if gen_sq_amb_fallen_north_2 == mine and squad_fell(sq_amb_fallen_north_2):
                        if sq_amb_fallen_north_2.count_at_firing_area() > 0:
                            print("restoration: sq_amb_fallen_north_2 fell (credited kills held its alive count at 0 for 3 s)")
                        else:
                            print("restoration: sq_amb_fallen_north_2 fell (its count held at 0 for 3 s)")
                        return 0

script watch_never_sq_amb_fallen_north_2():
    while true:
        sleep_until(placed_sq_amb_fallen_north_2)
        mine = gen_sq_amb_fallen_north_2
        waited = 0
        while placed_sq_amb_fallen_north_2 and gen_sq_amb_fallen_north_2 == mine and waited < 60 and not sq_amb_fallen_north_2.was_reported_alive():
            sleep(5)  # open value (ours): the step the 60 s are counted in (a placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_amb_fallen_north_2 and gen_sq_amb_fallen_north_2 == mine and waited >= 60 and not sq_amb_fallen_north_2.was_reported_alive():
            never_sq_amb_fallen_north_2 = true
        sleep_until(gen_sq_amb_fallen_north_2 != mine)

script log_sq_amb_fallen_north_2():
    while true:
        sleep(60)
        if placed_sq_amb_fallen_north_2 and not sq_amb_fallen_north_2_cleared:
            if sq_amb_fallen_north_2.was_reported_alive():
                print("restoration: sq_amb_fallen_north_2 was reported alive and has not fallen yet (no credited kills, no raw client count of 0 held for 3 s)")
            else:
                print("restoration: sq_amb_fallen_north_2 has not been reported alive yet")

script watch_sq_amb_fallen_south_1():
    log_sq_amb_fallen_south_1.wake()
    while true:
        while not placed_sq_amb_fallen_south_1:
            sleep_until(placed_sq_amb_fallen_south_1)
        rc = sleep_until_gone_sq_amb_fallen_south_1()
        sq_amb_fallen_south_1_cleared = true
        done = gen_sq_amb_fallen_south_1
        while gen_sq_amb_fallen_south_1 == done:
            sleep_until(gen_sq_amb_fallen_south_1 != done)

def sleep_until_gone_sq_amb_fallen_south_1():
    while true:
        mine = gen_sq_amb_fallen_south_1
        while not (sq_amb_fallen_south_1.was_reported_alive() or never_sq_amb_fallen_south_1) and gen_sq_amb_fallen_south_1 == mine:
            sleep_until(sq_amb_fallen_south_1.was_reported_alive() or never_sq_amb_fallen_south_1 or gen_sq_amb_fallen_south_1 != mine)
        if gen_sq_amb_fallen_south_1 == mine:
            if not sq_amb_fallen_south_1.was_reported_alive():
                print("restoration: the client never reported sq_amb_fallen_south_1 alive within 60 s of placing it, carrying on")
                return 1
            print("restoration: sq_amb_fallen_south_1 was reported alive, waiting for it to fall")
            while gen_sq_amb_fallen_south_1 == mine:
                sleep_until(squad_fell(sq_amb_fallen_south_1) or gen_sq_amb_fallen_south_1 != mine)
                if gen_sq_amb_fallen_south_1 == mine:
                    sleep_until_timeout(not squad_fell(sq_amb_fallen_south_1) or gen_sq_amb_fallen_south_1 != mine, 3)
                    if gen_sq_amb_fallen_south_1 == mine and squad_fell(sq_amb_fallen_south_1):
                        if sq_amb_fallen_south_1.count_at_firing_area() > 0:
                            print("restoration: sq_amb_fallen_south_1 fell (credited kills held its alive count at 0 for 3 s)")
                        else:
                            print("restoration: sq_amb_fallen_south_1 fell (its count held at 0 for 3 s)")
                        return 0

script watch_never_sq_amb_fallen_south_1():
    while true:
        sleep_until(placed_sq_amb_fallen_south_1)
        mine = gen_sq_amb_fallen_south_1
        waited = 0
        while placed_sq_amb_fallen_south_1 and gen_sq_amb_fallen_south_1 == mine and waited < 60 and not sq_amb_fallen_south_1.was_reported_alive():
            sleep(5)  # open value (ours): the step the 60 s are counted in (a placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_amb_fallen_south_1 and gen_sq_amb_fallen_south_1 == mine and waited >= 60 and not sq_amb_fallen_south_1.was_reported_alive():
            never_sq_amb_fallen_south_1 = true
        sleep_until(gen_sq_amb_fallen_south_1 != mine)

script log_sq_amb_fallen_south_1():
    while true:
        sleep(60)
        if placed_sq_amb_fallen_south_1 and not sq_amb_fallen_south_1_cleared:
            if sq_amb_fallen_south_1.was_reported_alive():
                print("restoration: sq_amb_fallen_south_1 was reported alive and has not fallen yet (no credited kills, no raw client count of 0 held for 3 s)")
            else:
                print("restoration: sq_amb_fallen_south_1 has not been reported alive yet")

# Every player of the party has been here (with one player: it has been here).
def passed():
    return sq_amb_fallen_north_2.area_passed()
