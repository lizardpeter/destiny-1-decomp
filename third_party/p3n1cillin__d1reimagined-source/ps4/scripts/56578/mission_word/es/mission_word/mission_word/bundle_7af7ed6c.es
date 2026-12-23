# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_word\mission_word\bundle_7af7ed6c.es
#
# The fortress: the bundle 0x7af7ed6c (slice set 48; no name found for it). Written: the squads
# (four defense, three sniper and three exploder squads, the miniboss and his posse, the hive
# surprise squad and the dropship), the intel object, the two triggers with their volumes
# (pt_release_enemies and pt_dropship) and the hideout monitor with its volume. The order and
# which trigger gates which group (the defenses on pt_release_enemies, the dropship on
# pt_dropship; inferred from the names) are ours. Not written: the siva hop-on and filter and the
# three tendril clouds, the intel's global, the fortress objective, the squad groups, the
# dropship's paths, the firing areas and influencer sets: nothing says what places them.

@activity_bundle(0x7af7ed6c)
bool defenses_done = false
bool surprise_done = false
trigger_volume tv_release_enemies
player_trigger pt_release_enemies bind(tv_release_enemies)
trigger_volume tv_dropship
player_trigger pt_dropship bind(tv_dropship)
object o_gl_intel
static_array<squad, 4> sq_fallen_defense
static_array<squad, 3> sq_fallen_sniper
static_array<squad, 3> sq_fallen_exploder
squad sq_miniboss_posse
squad sq_miniboss
squad sq_dropship
squad sq_hive_surprise
objective obj_fortress_discovery
trigger_volume tv_hideout
player_monitor pm_hideout bind(tv_hideout)
mission_word_squadwait cw_0
mission_word_squadwait cw_1
mission_word_squadwait cw_2
mission_word_squadwait cw_3
mission_word_squadwait cw_4
mission_word_squadwait cw_5
mission_word_squadwait cw_6
mission_word_squadwait cw_7
mission_word_squadwait cw_8
mission_word_squadwait cw_9
mission_word_squadwait cw_10
mission_word_squadwait cw_11
mission_word_squadwait cw_12
mission_word_squadwait cw_13

def arm_squad(sq):
    sq.set_objective(obj_fortress_discovery)

# The wait on a squad (ours, see mission_word_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_fallen_defense[0]:
        cw_0.mark()
    if sq == sq_fallen_defense[1]:
        cw_1.mark()
    if sq == sq_fallen_defense[2]:
        cw_2.mark()
    if sq == sq_fallen_defense[3]:
        cw_3.mark()
    if sq == sq_fallen_sniper[0]:
        cw_4.mark()
    if sq == sq_fallen_sniper[1]:
        cw_5.mark()
    if sq == sq_fallen_sniper[2]:
        cw_6.mark()
    if sq == sq_fallen_exploder[0]:
        cw_7.mark()
    if sq == sq_fallen_exploder[1]:
        cw_8.mark()
    if sq == sq_fallen_exploder[2]:
        cw_9.mark()
    if sq == sq_miniboss_posse:
        cw_10.mark()
    if sq == sq_miniboss:
        cw_11.mark()
    if sq == sq_dropship:
        cw_12.mark()
    if sq == sq_hive_surprise:
        cw_13.mark()
    pass

def squad_gone(sq):
    if sq == sq_fallen_defense[0]:
        return cw_0.gone(sq_fallen_defense[0], "sq_fallen_defense[0]", false, "")
    if sq == sq_fallen_defense[1]:
        return cw_1.gone(sq_fallen_defense[1], "sq_fallen_defense[1]", false, "")
    if sq == sq_fallen_defense[2]:
        return cw_2.gone(sq_fallen_defense[2], "sq_fallen_defense[2]", false, "")
    if sq == sq_fallen_defense[3]:
        return cw_3.gone(sq_fallen_defense[3], "sq_fallen_defense[3]", false, "")
    if sq == sq_fallen_sniper[0]:
        return cw_4.gone(sq_fallen_sniper[0], "sq_fallen_sniper[0]", false, "")
    if sq == sq_fallen_sniper[1]:
        return cw_5.gone(sq_fallen_sniper[1], "sq_fallen_sniper[1]", false, "")
    if sq == sq_fallen_sniper[2]:
        return cw_6.gone(sq_fallen_sniper[2], "sq_fallen_sniper[2]", false, "")
    if sq == sq_fallen_exploder[0]:
        return cw_7.gone(sq_fallen_exploder[0], "sq_fallen_exploder[0]", false, "")
    if sq == sq_fallen_exploder[1]:
        return cw_8.gone(sq_fallen_exploder[1], "sq_fallen_exploder[1]", false, "")
    if sq == sq_fallen_exploder[2]:
        return cw_9.gone(sq_fallen_exploder[2], "sq_fallen_exploder[2]", false, "")
    if sq == sq_miniboss_posse:
        return cw_10.gone(sq_miniboss_posse, "sq_miniboss_posse", false, "")
    if sq == sq_miniboss:
        return cw_11.gone(sq_miniboss, "sq_miniboss", true, "a boss")
    if sq == sq_dropship:
        return cw_12.skip("sq_dropship")
    if sq == sq_hive_surprise:
        return cw_13.gone(sq_hive_surprise, "sq_hive_surprise", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_fallen_defense[0], "sq_fallen_defense[0]", false, "") or held
        held = cw_1.observe(sq_fallen_defense[1], "sq_fallen_defense[1]", false, "") or held
        held = cw_2.observe(sq_fallen_defense[2], "sq_fallen_defense[2]", false, "") or held
        held = cw_3.observe(sq_fallen_defense[3], "sq_fallen_defense[3]", false, "") or held
        held = cw_4.observe(sq_fallen_sniper[0], "sq_fallen_sniper[0]", false, "") or held
        held = cw_5.observe(sq_fallen_sniper[1], "sq_fallen_sniper[1]", false, "") or held
        held = cw_6.observe(sq_fallen_sniper[2], "sq_fallen_sniper[2]", false, "") or held
        held = cw_7.observe(sq_fallen_exploder[0], "sq_fallen_exploder[0]", false, "") or held
        held = cw_8.observe(sq_fallen_exploder[1], "sq_fallen_exploder[1]", false, "") or held
        held = cw_9.observe(sq_fallen_exploder[2], "sq_fallen_exploder[2]", false, "") or held
        held = cw_10.observe(sq_miniboss_posse, "sq_miniboss_posse", false, "") or held
        held = cw_11.observe(sq_miniboss, "sq_miniboss", true, "a boss") or held
        held = cw_13.observe(sq_hive_surprise, "sq_hive_surprise", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_word: no squad report from the game yet in this world: waits hold")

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

def begin_defenses():
    sc_defenses.wake()

script sc_defenses():
    pt_release_enemies.reset()
    sleep_until(pt_release_enemies.is_triggered())
    place_squads([], [sq_fallen_defense])
    sleep_until(squads_dead([], [sq_fallen_defense]))
    place_squads([], [sq_fallen_sniper])
    sleep_until(squads_dead([], [sq_fallen_sniper]))
    place_squads([], [sq_fallen_exploder])
    sleep_until(squads_dead([], [sq_fallen_exploder]))
    place_squads([sq_miniboss_posse], [])
    sleep_until(squads_dead([sq_miniboss_posse], []))
    place_squads([sq_miniboss], [])
    sleep_until(squads_dead([sq_miniboss], []))
    defenses_done = true

def defenses_cleared():
    return defenses_done

def begin_surprise():
    sc_surprise.wake()

script sc_surprise():
    pt_dropship.reset()
    sleep_until(pt_dropship.is_triggered())
    place_squads([sq_dropship, sq_hive_surprise], [])
    sleep_until(squads_dead([sq_dropship, sq_hive_surprise], []))
    surprise_done = true

def surprise_cleared():
    return surprise_done

def arm_intel():
    o_gl_intel.create()

def hideout_reached():
    return pm_hideout.test_any_inside()
