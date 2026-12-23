# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_nightcrawler\quest_nightcrawler\bundle_651ac41f.es
#
# The halls and the arena: the bundle 0x651ac41f (slice set 40; no name found for it). Written:
# the 16 squads (the wormway squad, the wisdom and strength halls with their transition, wave and
# dropship squads and the arena's three squads) and the five player triggers with volumes that
# share a name with a squad (pt_wisdom_hall, pt_wisdom_wave, pt_strength_hall, pt_dropship_wisdom
# and pt_dropship_strength; that each gates the squads of its name is inferred). Not written: the
# strike front and bouncers triggers and the strength bouncers trigger, the ten dynamic objects,
# the loot monitor and filter, the lower citadel monitor and location, the ambush objective, the
# squad groups, the firing areas and influencer sets, the kill volumes, the bubble volume and the
# dropship paths and the globals: nothing says what places them.

@activity_bundle(0x651ac41f)
bool wisdom_done = false
bool strength_done = false
bool arena_done = false
trigger_volume tv_wisdom_hall
player_trigger pt_wisdom_hall bind(tv_wisdom_hall)
trigger_volume tv_wisdom_wave
player_trigger pt_wisdom_wave bind(tv_wisdom_wave)
trigger_volume tv_strength_hall
player_trigger pt_strength_hall bind(tv_strength_hall)
trigger_volume tv_dropship_wisdom
player_trigger pt_dropship_wisdom bind(tv_dropship_wisdom)
trigger_volume tv_dropship_strength
player_trigger pt_dropship_strength bind(tv_dropship_strength)
squad sq_hall_wisdom
objective obj_lowercitadel_amb1
squad sq_wisdom_trans
squad sq_wisdom_wave1
squad sq_wisdom_wave2
squad sq_drop_wisdom
squad sq_drop_wisdom_cutter
squad sq_wormway
squad sq_hall_strength
squad sq_strength_trans
squad sq_strength_wave1
squad sq_strength_wave2
squad sq_drop_strength
squad sq_drop_strength_cutter
squad sq_arena
squad sq_arena_minions
squad sq_arena_minions_2
quest_nightcrawler_squadwait cw_0
quest_nightcrawler_squadwait cw_1
quest_nightcrawler_squadwait cw_2
quest_nightcrawler_squadwait cw_3
quest_nightcrawler_squadwait cw_4
quest_nightcrawler_squadwait cw_5
quest_nightcrawler_squadwait cw_6
quest_nightcrawler_squadwait cw_7
quest_nightcrawler_squadwait cw_8
quest_nightcrawler_squadwait cw_9
quest_nightcrawler_squadwait cw_10
quest_nightcrawler_squadwait cw_11
quest_nightcrawler_squadwait cw_12
quest_nightcrawler_squadwait cw_13
quest_nightcrawler_squadwait cw_14
quest_nightcrawler_squadwait cw_15

def arm_squad(sq):
    sq.set_objective(obj_lowercitadel_amb1)

# The wait on a squad (ours, see quest_nightcrawler_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_hall_wisdom:
        cw_0.mark()
    if sq == sq_wisdom_trans:
        cw_1.mark()
    if sq == sq_wisdom_wave1:
        cw_2.mark()
    if sq == sq_wisdom_wave2:
        cw_3.mark()
    if sq == sq_drop_wisdom:
        cw_4.mark()
    if sq == sq_drop_wisdom_cutter:
        cw_5.mark()
    if sq == sq_wormway:
        cw_6.mark()
    if sq == sq_hall_strength:
        cw_7.mark()
    if sq == sq_strength_trans:
        cw_8.mark()
    if sq == sq_strength_wave1:
        cw_9.mark()
    if sq == sq_strength_wave2:
        cw_10.mark()
    if sq == sq_drop_strength:
        cw_11.mark()
    if sq == sq_drop_strength_cutter:
        cw_12.mark()
    if sq == sq_arena:
        cw_13.mark()
    if sq == sq_arena_minions:
        cw_14.mark()
    if sq == sq_arena_minions_2:
        cw_15.mark()
    pass

def squad_gone(sq):
    if sq == sq_hall_wisdom:
        return cw_0.gone(sq_hall_wisdom, "sq_hall_wisdom", false, "")
    if sq == sq_wisdom_trans:
        return cw_1.gone(sq_wisdom_trans, "sq_wisdom_trans", false, "")
    if sq == sq_wisdom_wave1:
        return cw_2.gone(sq_wisdom_wave1, "sq_wisdom_wave1", false, "")
    if sq == sq_wisdom_wave2:
        return cw_3.gone(sq_wisdom_wave2, "sq_wisdom_wave2", false, "")
    if sq == sq_drop_wisdom:
        return cw_4.gone(sq_drop_wisdom, "sq_drop_wisdom", false, "")
    if sq == sq_drop_wisdom_cutter:
        return cw_5.skip("sq_drop_wisdom_cutter")
    if sq == sq_wormway:
        return cw_6.gone(sq_wormway, "sq_wormway", false, "")
    if sq == sq_hall_strength:
        return cw_7.gone(sq_hall_strength, "sq_hall_strength", false, "")
    if sq == sq_strength_trans:
        return cw_8.gone(sq_strength_trans, "sq_strength_trans", false, "")
    if sq == sq_strength_wave1:
        return cw_9.gone(sq_strength_wave1, "sq_strength_wave1", false, "")
    if sq == sq_strength_wave2:
        return cw_10.gone(sq_strength_wave2, "sq_strength_wave2", false, "")
    if sq == sq_drop_strength:
        return cw_11.gone(sq_drop_strength, "sq_drop_strength", false, "")
    if sq == sq_drop_strength_cutter:
        return cw_12.skip("sq_drop_strength_cutter")
    if sq == sq_arena:
        return cw_13.gone(sq_arena, "sq_arena", false, "")
    if sq == sq_arena_minions:
        return cw_14.gone(sq_arena_minions, "sq_arena_minions", false, "")
    if sq == sq_arena_minions_2:
        return cw_15.gone(sq_arena_minions_2, "sq_arena_minions_2", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_hall_wisdom, "sq_hall_wisdom", false, "") or held
        held = cw_1.observe(sq_wisdom_trans, "sq_wisdom_trans", false, "") or held
        held = cw_2.observe(sq_wisdom_wave1, "sq_wisdom_wave1", false, "") or held
        held = cw_3.observe(sq_wisdom_wave2, "sq_wisdom_wave2", false, "") or held
        held = cw_4.observe(sq_drop_wisdom, "sq_drop_wisdom", false, "") or held
        held = cw_6.observe(sq_wormway, "sq_wormway", false, "") or held
        held = cw_7.observe(sq_hall_strength, "sq_hall_strength", false, "") or held
        held = cw_8.observe(sq_strength_trans, "sq_strength_trans", false, "") or held
        held = cw_9.observe(sq_strength_wave1, "sq_strength_wave1", false, "") or held
        held = cw_10.observe(sq_strength_wave2, "sq_strength_wave2", false, "") or held
        held = cw_11.observe(sq_drop_strength, "sq_drop_strength", false, "") or held
        held = cw_13.observe(sq_arena, "sq_arena", false, "") or held
        held = cw_14.observe(sq_arena_minions, "sq_arena_minions", false, "") or held
        held = cw_15.observe(sq_arena_minions_2, "sq_arena_minions_2", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_nightcrawler: no squad report from the game yet in this world: waits hold")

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

def begin_halls():
    sc_wisdom.wake()
    sc_strength.wake()

script sc_wisdom():
    pt_wisdom_hall.reset()
    sleep_until(pt_wisdom_hall.is_triggered())
    place_squads([sq_hall_wisdom], [])
    sleep_until(squads_dead([sq_hall_wisdom], []))
    arm_squad(sq_wisdom_trans)
    sq_wisdom_trans.set_task("0xDE76F79F")  # ours (name match)
    carry_mark(sq_wisdom_trans)
    sq_wisdom_trans.place()
    sleep_until(squads_dead([sq_wisdom_trans], []))
    pt_wisdom_wave.reset()
    sleep_until(pt_wisdom_wave.is_triggered())
    place_squads([sq_wisdom_wave1], [])
    sleep_until(squads_dead([sq_wisdom_wave1], []))
    place_squads([sq_wisdom_wave2], [])
    sleep_until(squads_dead([sq_wisdom_wave2], []))
    pt_dropship_wisdom.reset()
    sleep_until(pt_dropship_wisdom.is_triggered())
    place_squads([sq_drop_wisdom, sq_drop_wisdom_cutter], [])
    sleep_until(squads_dead([sq_drop_wisdom, sq_drop_wisdom_cutter], []))
    wisdom_done = true

script sc_strength():
    arm_squad(sq_wormway)
    sq_wormway.set_task("0xF25CEA8D")  # ours (name match)
    carry_mark(sq_wormway)
    sq_wormway.place()
    sleep_until(squads_dead([sq_wormway], []))
    pt_strength_hall.reset()
    sleep_until(pt_strength_hall.is_triggered())
    place_squads([sq_hall_strength], [])
    sleep_until(squads_dead([sq_hall_strength], []))
    arm_squad(sq_strength_trans)
    sq_strength_trans.set_task("0xE60B0F71")  # ours (name match)
    carry_mark(sq_strength_trans)
    sq_strength_trans.place()
    sleep_until(squads_dead([sq_strength_trans], []))
    place_squads([sq_strength_wave1], [])
    sleep_until(squads_dead([sq_strength_wave1], []))
    place_squads([sq_strength_wave2], [])
    sleep_until(squads_dead([sq_strength_wave2], []))
    pt_dropship_strength.reset()
    sleep_until(pt_dropship_strength.is_triggered())
    place_squads([sq_drop_strength, sq_drop_strength_cutter], [])
    sleep_until(squads_dead([sq_drop_strength, sq_drop_strength_cutter], []))
    strength_done = true

def halls_cleared():
    return wisdom_done and strength_done

def begin_arena():
    sc_arena.wake()

script sc_arena():
    arm_squad(sq_arena)
    sq_arena.set_task("0x288BE48A")  # ours (name match)
    carry_mark(sq_arena)
    sq_arena.place()
    sleep_until(squads_dead([sq_arena], []))
    arm_squad(sq_arena_minions)
    sq_arena_minions.set_task("0x91D0E73E")  # ours (name match)
    carry_mark(sq_arena_minions)
    sq_arena_minions.place()
    sleep_until(squads_dead([sq_arena_minions], []))
    place_squads([sq_arena_minions_2], [])
    sleep_until(squads_dead([sq_arena_minions_2], []))
    arena_done = true

def arena_cleared():
    return arena_done
