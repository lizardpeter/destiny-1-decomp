# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_lithium\quest_lithium\bundle_75bb76f0.es
#
# The mesa: the bundle 0x75bb76f0 (slice set 112; no name found for it). Written: the boss squad
# sq_spider_boss and the four waves of the quest encounter (quest_encounter_wave00, wave01,
# skirmish00 and wave02: their primary, secondary and anchor squads). The waves' order is ours
# (inferred from the names). Not written: the waves' spawner squads, the three dropship spawners
# (their dropship, pilot and fallback squads and paths), the door lock (pt_lock_door, tv_lock_door
# and mesa_prox_door), the enemy objective (mesa_encounter.ai_objective), the prefab and squad
# group rows, the firing areas and influencer sets: nothing says what places them.

@activity_bundle(0x75bb76f0)
bool waves_done = false
bool boss_done = false
squad sq_spider_boss
quest_lithium_wave quest_encounter_wave00
quest_lithium_wave quest_encounter_wave01
quest_lithium_skirmish quest_encounter_skirmish00
quest_lithium_wave_b quest_encounter_wave02
quest_lithium_squadwait cw_0
encounter_handle bundle_525631ef  # recorded sequences

def arm_squad(sq):
    pass

# The wait on a squad (ours, see quest_lithium_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_spider_boss:
        cw_0.mark()
    pass

def squad_gone(sq):
    if sq == sq_spider_boss:
        return cw_0.gone(sq_spider_boss, "sq_spider_boss", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_spider_boss, "sq_spider_boss", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_lithium: no squad report from the game yet in this world: waits hold")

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

def begin_waves():
    sc_waves.wake()

script sc_waves():
    quest_encounter_wave00.place_all()
    sleep_until(quest_encounter_wave00.dead())
    quest_encounter_wave01.place_all()
    sleep_until(quest_encounter_wave01.dead())
    quest_encounter_skirmish00.place_all()
    sleep_until(quest_encounter_skirmish00.dead())
    quest_encounter_wave02.place_all()
    sleep_until(quest_encounter_wave02.dead())
    waves_done = true

def waves_cleared():
    return waves_done

def begin_boss():
    sc_boss.wake()

script sc_boss():
    place_squads([sq_spider_boss], [])
    sleep_until(squads_dead([sq_spider_boss], []))
    boss_done = true

def boss_cleared():
    return boss_done

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_spider_boss.area_entered()

# recorded sequences (tools/strike-gen/sequences.tsv)
@startup()
script seq_cue_1():
    sleep_until(sq_spider_boss.was_reported_alive())
    sleep_until(sq_spider_boss.alive_count() == 0)
    sleep(2.4)
    bundle_525631ef.msm_lit_050_010_seq.cue_start()
# end of recorded sequences
