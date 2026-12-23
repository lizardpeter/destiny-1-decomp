# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_paper\quest_paper\bundle_d1806916.es
#
# The subway: the bundle 0xd1806916 (slice set 176; no name found for it). Written: the 15 squads
# of its two encounters (the three fodder dropship squads and the warp gate's squad among them:
# pf_enc_2_warp_gate, an instance of quest_paper_gate). The groups and their order are ours
# (inferred from the names). Not written: the invincible warp gate object and its filter, the two
# AI objectives, the three monitors and volumes, the squad groups and the pilots, the firing areas
# and influencer sets.

@activity_bundle(0xd1806916)
bool action_done = false
squad _sq_enc_1_hydra
squad _sq_enc_1_goblins_left
squad _sq_enc_1_goblins_right
squad _sq_enc_1_hobgoblins_left
squad _sq_enc_1_goblins_rear
squad _sq_enc_1_minotaur_rear
squad _sq_enc_2_goblin_fodder_dropship_1
squad _sq_enc_2_goblin_fodder_dropship_2
squad _sq_enc_2_goblin_fodder_dropship_3
squad _sq_enc_2_hobgoblins_front_train
squad _sq_enc_2_goblins_front
squad _sq_enc_2_goblins_mid
static_array<squad, 3> _sq_enc_2_goblin_fodder
quest_paper_gate pf_enc_2_warp_gate
quest_paper_squadwait cw_0
quest_paper_squadwait cw_1
quest_paper_squadwait cw_2
quest_paper_squadwait cw_3
quest_paper_squadwait cw_4
quest_paper_squadwait cw_5
quest_paper_squadwait cw_6
quest_paper_squadwait cw_7
quest_paper_squadwait cw_8
quest_paper_squadwait cw_9
quest_paper_squadwait cw_10
quest_paper_squadwait cw_11

def arm_squad(sq):
    pass

# The wait on a squad (ours, see quest_paper_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == _sq_enc_1_hydra:
        cw_0.mark()
    if sq == _sq_enc_1_goblins_left:
        cw_1.mark()
    if sq == _sq_enc_1_goblins_right:
        cw_2.mark()
    if sq == _sq_enc_1_hobgoblins_left:
        cw_3.mark()
    if sq == _sq_enc_1_goblins_rear:
        cw_4.mark()
    if sq == _sq_enc_1_minotaur_rear:
        cw_5.mark()
    if sq == _sq_enc_2_hobgoblins_front_train:
        cw_6.mark()
    if sq == _sq_enc_2_goblins_front:
        cw_7.mark()
    if sq == _sq_enc_2_goblins_mid:
        cw_8.mark()
    if sq == _sq_enc_2_goblin_fodder[0]:
        cw_9.mark()
    if sq == _sq_enc_2_goblin_fodder[1]:
        cw_10.mark()
    if sq == _sq_enc_2_goblin_fodder[2]:
        cw_11.mark()
    pass

def squad_gone(sq):
    if sq == _sq_enc_1_hydra:
        return cw_0.gone(_sq_enc_1_hydra, "_sq_enc_1_hydra", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_1_goblins_left:
        return cw_1.gone(_sq_enc_1_goblins_left, "_sq_enc_1_goblins_left", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_1_goblins_right:
        return cw_2.gone(_sq_enc_1_goblins_right, "_sq_enc_1_goblins_right", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_1_hobgoblins_left:
        return cw_3.gone(_sq_enc_1_hobgoblins_left, "_sq_enc_1_hobgoblins_left", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_1_goblins_rear:
        return cw_4.gone(_sq_enc_1_goblins_rear, "_sq_enc_1_goblins_rear", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_1_minotaur_rear:
        return cw_5.gone(_sq_enc_1_minotaur_rear, "_sq_enc_1_minotaur_rear", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_hobgoblins_front_train:
        return cw_6.gone(_sq_enc_2_hobgoblins_front_train, "_sq_enc_2_hobgoblins_front_train", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_goblins_front:
        return cw_7.gone(_sq_enc_2_goblins_front, "_sq_enc_2_goblins_front", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_goblins_mid:
        return cw_8.gone(_sq_enc_2_goblins_mid, "_sq_enc_2_goblins_mid", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_goblin_fodder[0]:
        return cw_9.gone(_sq_enc_2_goblin_fodder[0], "_sq_enc_2_goblin_fodder[0]", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_goblin_fodder[1]:
        return cw_10.gone(_sq_enc_2_goblin_fodder[1], "_sq_enc_2_goblin_fodder[1]", true, "in the last fight of this world, before its end")
    if sq == _sq_enc_2_goblin_fodder[2]:
        return cw_11.gone(_sq_enc_2_goblin_fodder[2], "_sq_enc_2_goblin_fodder[2]", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(_sq_enc_1_hydra, "_sq_enc_1_hydra", true, "in the last fight of this world, before its end") or held
        held = cw_1.observe(_sq_enc_1_goblins_left, "_sq_enc_1_goblins_left", true, "in the last fight of this world, before its end") or held
        held = cw_2.observe(_sq_enc_1_goblins_right, "_sq_enc_1_goblins_right", true, "in the last fight of this world, before its end") or held
        held = cw_3.observe(_sq_enc_1_hobgoblins_left, "_sq_enc_1_hobgoblins_left", true, "in the last fight of this world, before its end") or held
        held = cw_4.observe(_sq_enc_1_goblins_rear, "_sq_enc_1_goblins_rear", true, "in the last fight of this world, before its end") or held
        held = cw_5.observe(_sq_enc_1_minotaur_rear, "_sq_enc_1_minotaur_rear", true, "in the last fight of this world, before its end") or held
        held = cw_6.observe(_sq_enc_2_hobgoblins_front_train, "_sq_enc_2_hobgoblins_front_train", true, "in the last fight of this world, before its end") or held
        held = cw_7.observe(_sq_enc_2_goblins_front, "_sq_enc_2_goblins_front", true, "in the last fight of this world, before its end") or held
        held = cw_8.observe(_sq_enc_2_goblins_mid, "_sq_enc_2_goblins_mid", true, "in the last fight of this world, before its end") or held
        held = cw_9.observe(_sq_enc_2_goblin_fodder[0], "_sq_enc_2_goblin_fodder[0]", true, "in the last fight of this world, before its end") or held
        held = cw_10.observe(_sq_enc_2_goblin_fodder[1], "_sq_enc_2_goblin_fodder[1]", true, "in the last fight of this world, before its end") or held
        held = cw_11.observe(_sq_enc_2_goblin_fodder[2], "_sq_enc_2_goblin_fodder[2]", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_paper: no squad report from the game yet in this world: waits hold")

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

def begin_action():
    pf_enc_2_warp_gate.place_all()
    sc_action.wake()

script sc_action():
    place_squads([_sq_enc_1_hydra, _sq_enc_1_goblins_left, _sq_enc_1_goblins_right, _sq_enc_1_hobgoblins_left, _sq_enc_1_goblins_rear, _sq_enc_1_minotaur_rear], [])
    sleep_until(squads_dead([_sq_enc_1_hydra, _sq_enc_1_goblins_left, _sq_enc_1_goblins_right, _sq_enc_1_hobgoblins_left, _sq_enc_1_goblins_rear, _sq_enc_1_minotaur_rear], []))
    place_squads([_sq_enc_2_goblin_fodder_dropship_1, _sq_enc_2_goblin_fodder_dropship_2, _sq_enc_2_goblin_fodder_dropship_3], [])
    place_squads([_sq_enc_2_hobgoblins_front_train, _sq_enc_2_goblins_front, _sq_enc_2_goblins_mid], [_sq_enc_2_goblin_fodder])
    sleep_until(squads_dead([_sq_enc_2_hobgoblins_front_train, _sq_enc_2_goblins_front, _sq_enc_2_goblins_mid], [_sq_enc_2_goblin_fodder]))
    action_done = true

def action_cleared():
    return action_done
