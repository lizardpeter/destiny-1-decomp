# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_pact\mission_pact\bundle_99f4fbfa.es
#
# The hive shore: the bundle 0x99f4fbfa (slice set 120; no name found for it). Written: the squads
# one run of the live capture shows change, in that order: the Hive entrance thrall, then the
# Fallen servitor, the Fallen cave squads 02 and 03 and the Hive cave squads (left, right), then
# the Fallen cave squads 04a and 04b; and the five spawn triggers it crosses
# (pt_hive_road_mid01_spawn, pt_entrance_activate, pt_cave_spawn, pt_fallen_cave_04_spawn,
# pt_cave_spawn_fallback), declared (what each gates is not observed). Not written: the Fallen
# pike guards, dropship and entrance squads, the Hive road, entrance front and back squads, the
# shrieker and cave 01 squads, the despawn monitors, the control point sets, the kill volumes and
# the two objective rows: one run of the live capture does not show them change and what places
# them is not in the rows.

@activity_bundle(0x99f4fbfa)
bool cave_done = false
trigger_volume tv_hive_road_mid01_spawn
player_trigger pt_hive_road_mid01_spawn bind(tv_hive_road_mid01_spawn)
trigger_volume tv_entrance_activate
player_trigger pt_entrance_activate bind(tv_entrance_activate)
trigger_volume tv_cave_spawn
player_trigger pt_cave_spawn bind(tv_cave_spawn)
trigger_volume tv_cave_spawn_fallback
player_trigger pt_cave_spawn_fallback bind(tv_cave_spawn_fallback)
trigger_volume tv_fallen_cave_04_spawn
player_trigger pt_fallen_cave_04_spawn bind(tv_fallen_cave_04_spawn)
squad sq_hive_entrance_thrall01
squad sq_fallen_servitor
squad sq_fallen_cave02
squad sq_fallen_cave03
squad sq_hive_cave_left01
squad sq_hive_cave_right01
squad sq_fallen_cave04a
squad sq_fallen_cave04b
mission_pact_squadwait cw_0
mission_pact_squadwait cw_1
mission_pact_squadwait cw_2
mission_pact_squadwait cw_3
mission_pact_squadwait cw_4
mission_pact_squadwait cw_5
mission_pact_squadwait cw_6

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_pact_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_fallen_servitor:
        cw_0.mark()
    if sq == sq_fallen_cave02:
        cw_1.mark()
    if sq == sq_fallen_cave03:
        cw_2.mark()
    if sq == sq_hive_cave_left01:
        cw_3.mark()
    if sq == sq_hive_cave_right01:
        cw_4.mark()
    if sq == sq_fallen_cave04a:
        cw_5.mark()
    if sq == sq_fallen_cave04b:
        cw_6.mark()
    pass

def squad_gone(sq):
    if sq == sq_fallen_servitor:
        return cw_0.gone(sq_fallen_servitor, "sq_fallen_servitor", false, "")
    if sq == sq_fallen_cave02:
        return cw_1.gone(sq_fallen_cave02, "sq_fallen_cave02", false, "")
    if sq == sq_fallen_cave03:
        return cw_2.gone(sq_fallen_cave03, "sq_fallen_cave03", false, "")
    if sq == sq_hive_cave_left01:
        return cw_3.gone(sq_hive_cave_left01, "sq_hive_cave_left01", false, "")
    if sq == sq_hive_cave_right01:
        return cw_4.gone(sq_hive_cave_right01, "sq_hive_cave_right01", false, "")
    if sq == sq_fallen_cave04a:
        return cw_5.gone(sq_fallen_cave04a, "sq_fallen_cave04a", false, "")
    if sq == sq_fallen_cave04b:
        return cw_6.gone(sq_fallen_cave04b, "sq_fallen_cave04b", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_fallen_servitor, "sq_fallen_servitor", false, "") or held
        held = cw_1.observe(sq_fallen_cave02, "sq_fallen_cave02", false, "") or held
        held = cw_2.observe(sq_fallen_cave03, "sq_fallen_cave03", false, "") or held
        held = cw_3.observe(sq_hive_cave_left01, "sq_hive_cave_left01", false, "") or held
        held = cw_4.observe(sq_hive_cave_right01, "sq_hive_cave_right01", false, "") or held
        held = cw_5.observe(sq_fallen_cave04a, "sq_fallen_cave04a", false, "") or held
        held = cw_6.observe(sq_fallen_cave04b, "sq_fallen_cave04b", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_pact: no squad report from the game yet in this world: waits hold")

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        carry_mark(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
            carry_mark(sq)
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

def arrays_dead(groups):
    ok = true
    for group in groups:
        for sq in group:
            if not squad_gone(sq):
                ok = false
    return ok

def squads_dead(squads, groups):
    a = group_dead(squads)
    b = arrays_dead(groups)
    return a and b

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

# place() on this one squad fails in the offline host (it reads "Attempt to call a table value" for the squad's own place); respawn() puts the same bodies down. Open: why (README).
def place_entrance():
    sq_hive_entrance_thrall01.respawn()

def begin_cave():
    sc_cave.wake()

# The squads in the order one run of the live capture shows them change; the placement is ours, the order is capture.
# OPEN: in the live capture (51539) the last two (04a, then 04b) change about 33 s after the first cave squads and 7 to 9 s BEFORE the client reports
# pt_fallen_cave_04_spawn, so that trigger is not what places them (gating on it can strand a player). What does place them is not known; they are
# placed with the others, as before, and no timer is guessed.
script sc_cave():
    place_squads([sq_fallen_servitor], [])
    place_squads([sq_fallen_cave02], [])
    place_squads([sq_fallen_cave03], [])
    place_squads([sq_hive_cave_left01], [])
    place_squads([sq_hive_cave_right01], [])
    place_squads([sq_fallen_cave04a], [])
    place_squads([sq_fallen_cave04b], [])
    sleep_until(squads_dead([sq_fallen_servitor, sq_fallen_cave02, sq_fallen_cave03, sq_hive_cave_left01, sq_hive_cave_right01, sq_fallen_cave04a, sq_fallen_cave04b], []))
    cave_done = true

def cave_cleared():
    return cave_done
