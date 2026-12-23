# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_reliquary\strike_reliquary\enc_mind_a_reliquary.es
#
# Mind A: the encounter of access_minda, in the bundle whose group id is 0x31978f1d (slice set
# 128, region mind_a; its name was not found, so the file name is ours). The fodder squads at
# the room's volume, the vent and hallway shanks, the blight squads and the arc hall, then the
# Fallen. The Taken fodder squads (names with taken) are not placed. Authored from the row names
# (objective_reliquary_mind_a is the bundle's one objective); the order of the squads is ours.
# Not written: the shank spawn machines, the arc fences and arc hallway objects, the carried
# object and its receptacles (specops_carry_seraph), the destructible placement, the blight and
# polyp prefabs, the Taken mines and the ammo crates.

@activity_bundle(0x31978F1D)
bool fodder_done = false
bool blight_done = false
bool fallen_done = false
squad sq_mind_a_fodder
squad sq_mind_a_fodder_anchor
squad sq_mind_a_fodder_1
squad sq_mind_a_fodder_1a
squad sq_mind_a_fodder_1b
squad sq_mind_a_fodder_1_named
squad sq_mind_a_fodder_anchor_1
squad sq_mind_a_fodder_2
squad sq_mind_a_fodder_2a
squad sq_mind_a_fodder_anchor_2
squad sq_mind_a_fodder_3
squad sq_mind_a_fodder_anchor_3
squad sq_mind_a_fodder_4
squad sq_mind_a_fodder_anchor_4
squad sq_mind_a_blight
squad sq_mind_a_blight_1
squad sq_mind_a_blight_2
squad sq_mind_a_blight_2a
squad sq_mind_a_blight_anchor
squad sq_mind_a_blight_1_anchor
squad sq_mind_a_blight_2_anchor
squad sq_mind_a_blight_2_anchor_named
squad sq_mind_a_blight_2_anchor_thrall
squad sq_mind_a_blight_2_anchor_named_thrall
squad sq_mind_a_blight_turrets
squad sq_mind_a_hallway_shanks
squad sq_mind_a_fallen
squad sq_mind_a_fallen_anchor
squad sq_mind_a_fallen_anchor_named
squad sq_mind_a_fallen_1
squad sq_mind_a_fallen_anchor_1
squad sq_mind_a_fallen_2
squad sq_mind_a_fallen_2a
squad sq_mind_a_fallen_3
squad sq_mind_a_fallen_3a
squad sq_mind_a_fallen_3b
squad sq_mind_a_fallen_3c
squad sq_mind_a_vents
squad sq_mind_a_vents_1
squad sq_mind_a_arc_hall
squad sq_mind_a_arc_hall_1
squad sq_mind_a_arc_hall_2
squad sq_mind_a_arc_hall_3
squad sq_mind_a_arc_hall_4
squad sq_mind_a_arc_hall_5
trigger_volume tv_sq_mind_a_fodder
player_trigger pt_sq_mind_a_fodder bind(tv_sq_mind_a_fodder)
strike_reliquary_squadwait cw_0
strike_reliquary_squadwait cw_1
strike_reliquary_squadwait cw_2
strike_reliquary_squadwait cw_3
strike_reliquary_squadwait cw_4
strike_reliquary_squadwait cw_5
strike_reliquary_squadwait cw_6
strike_reliquary_squadwait cw_7
strike_reliquary_squadwait cw_8
strike_reliquary_squadwait cw_9
strike_reliquary_squadwait cw_10
strike_reliquary_squadwait cw_11
strike_reliquary_squadwait cw_12
strike_reliquary_squadwait cw_13
strike_reliquary_squadwait cw_14
strike_reliquary_squadwait cw_15
strike_reliquary_squadwait cw_16
strike_reliquary_squadwait cw_17
strike_reliquary_squadwait cw_18
strike_reliquary_squadwait cw_19
strike_reliquary_squadwait cw_20
strike_reliquary_squadwait cw_21
strike_reliquary_squadwait cw_22
strike_reliquary_squadwait cw_23
strike_reliquary_squadwait cw_24
strike_reliquary_squadwait cw_25
strike_reliquary_squadwait cw_26
strike_reliquary_squadwait cw_27
strike_reliquary_squadwait cw_28
strike_reliquary_squadwait cw_29
strike_reliquary_squadwait cw_30
strike_reliquary_squadwait cw_31
strike_reliquary_squadwait cw_32
strike_reliquary_squadwait cw_33
strike_reliquary_squadwait cw_34
strike_reliquary_squadwait cw_35
strike_reliquary_squadwait cw_36
strike_reliquary_squadwait cw_37
strike_reliquary_squadwait cw_38
strike_reliquary_squadwait cw_39
strike_reliquary_squadwait cw_40
strike_reliquary_squadwait cw_41
strike_reliquary_squadwait cw_42
strike_reliquary_squadwait cw_43
strike_reliquary_squadwait cw_44

# The wait on a squad (ours, see strike_reliquary_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_mind_a_fodder:
        cw_0.mark()
    if sq == sq_mind_a_fodder_anchor:
        cw_1.mark()
    if sq == sq_mind_a_fodder_1:
        cw_2.mark()
    if sq == sq_mind_a_fodder_1a:
        cw_3.mark()
    if sq == sq_mind_a_fodder_1b:
        cw_4.mark()
    if sq == sq_mind_a_fodder_1_named:
        cw_5.mark()
    if sq == sq_mind_a_fodder_anchor_1:
        cw_6.mark()
    if sq == sq_mind_a_fodder_2:
        cw_7.mark()
    if sq == sq_mind_a_fodder_2a:
        cw_8.mark()
    if sq == sq_mind_a_fodder_anchor_2:
        cw_9.mark()
    if sq == sq_mind_a_fodder_3:
        cw_10.mark()
    if sq == sq_mind_a_fodder_anchor_3:
        cw_11.mark()
    if sq == sq_mind_a_fodder_4:
        cw_12.mark()
    if sq == sq_mind_a_fodder_anchor_4:
        cw_13.mark()
    if sq == sq_mind_a_hallway_shanks:
        cw_14.mark()
    if sq == sq_mind_a_vents:
        cw_15.mark()
    if sq == sq_mind_a_vents_1:
        cw_16.mark()
    if sq == sq_mind_a_blight:
        cw_17.mark()
    if sq == sq_mind_a_blight_1:
        cw_18.mark()
    if sq == sq_mind_a_blight_2:
        cw_19.mark()
    if sq == sq_mind_a_blight_2a:
        cw_20.mark()
    if sq == sq_mind_a_blight_anchor:
        cw_21.mark()
    if sq == sq_mind_a_blight_1_anchor:
        cw_22.mark()
    if sq == sq_mind_a_blight_2_anchor:
        cw_23.mark()
    if sq == sq_mind_a_blight_2_anchor_named:
        cw_24.mark()
    if sq == sq_mind_a_blight_2_anchor_thrall:
        cw_25.mark()
    if sq == sq_mind_a_blight_2_anchor_named_thrall:
        cw_26.mark()
    if sq == sq_mind_a_blight_turrets:
        cw_27.mark()
    if sq == sq_mind_a_arc_hall:
        cw_28.mark()
    if sq == sq_mind_a_arc_hall_1:
        cw_29.mark()
    if sq == sq_mind_a_arc_hall_2:
        cw_30.mark()
    if sq == sq_mind_a_arc_hall_3:
        cw_31.mark()
    if sq == sq_mind_a_arc_hall_4:
        cw_32.mark()
    if sq == sq_mind_a_arc_hall_5:
        cw_33.mark()
    if sq == sq_mind_a_fallen:
        cw_34.mark()
    if sq == sq_mind_a_fallen_anchor:
        cw_35.mark()
    if sq == sq_mind_a_fallen_anchor_named:
        cw_36.mark()
    if sq == sq_mind_a_fallen_1:
        cw_37.mark()
    if sq == sq_mind_a_fallen_anchor_1:
        cw_38.mark()
    if sq == sq_mind_a_fallen_2:
        cw_39.mark()
    if sq == sq_mind_a_fallen_2a:
        cw_40.mark()
    if sq == sq_mind_a_fallen_3:
        cw_41.mark()
    if sq == sq_mind_a_fallen_3a:
        cw_42.mark()
    if sq == sq_mind_a_fallen_3b:
        cw_43.mark()
    if sq == sq_mind_a_fallen_3c:
        cw_44.mark()
    pass

def squad_gone(sq):
    if sq == sq_mind_a_fodder:
        return cw_0.gone(sq_mind_a_fodder, "sq_mind_a_fodder", false, "")
    if sq == sq_mind_a_fodder_anchor:
        return cw_1.gone(sq_mind_a_fodder_anchor, "sq_mind_a_fodder_anchor", false, "")
    if sq == sq_mind_a_fodder_1:
        return cw_2.gone(sq_mind_a_fodder_1, "sq_mind_a_fodder_1", false, "")
    if sq == sq_mind_a_fodder_1a:
        return cw_3.gone(sq_mind_a_fodder_1a, "sq_mind_a_fodder_1a", false, "")
    if sq == sq_mind_a_fodder_1b:
        return cw_4.gone(sq_mind_a_fodder_1b, "sq_mind_a_fodder_1b", false, "")
    if sq == sq_mind_a_fodder_1_named:
        return cw_5.gone(sq_mind_a_fodder_1_named, "sq_mind_a_fodder_1_named", false, "")
    if sq == sq_mind_a_fodder_anchor_1:
        return cw_6.gone(sq_mind_a_fodder_anchor_1, "sq_mind_a_fodder_anchor_1", false, "")
    if sq == sq_mind_a_fodder_2:
        return cw_7.gone(sq_mind_a_fodder_2, "sq_mind_a_fodder_2", false, "")
    if sq == sq_mind_a_fodder_2a:
        return cw_8.gone(sq_mind_a_fodder_2a, "sq_mind_a_fodder_2a", false, "")
    if sq == sq_mind_a_fodder_anchor_2:
        return cw_9.gone(sq_mind_a_fodder_anchor_2, "sq_mind_a_fodder_anchor_2", false, "")
    if sq == sq_mind_a_fodder_3:
        return cw_10.gone(sq_mind_a_fodder_3, "sq_mind_a_fodder_3", false, "")
    if sq == sq_mind_a_fodder_anchor_3:
        return cw_11.gone(sq_mind_a_fodder_anchor_3, "sq_mind_a_fodder_anchor_3", false, "")
    if sq == sq_mind_a_fodder_4:
        return cw_12.gone(sq_mind_a_fodder_4, "sq_mind_a_fodder_4", false, "")
    if sq == sq_mind_a_fodder_anchor_4:
        return cw_13.gone(sq_mind_a_fodder_anchor_4, "sq_mind_a_fodder_anchor_4", false, "")
    if sq == sq_mind_a_hallway_shanks:
        return cw_14.gone(sq_mind_a_hallway_shanks, "sq_mind_a_hallway_shanks", false, "")
    if sq == sq_mind_a_vents:
        return cw_15.gone(sq_mind_a_vents, "sq_mind_a_vents", false, "")
    if sq == sq_mind_a_vents_1:
        return cw_16.gone(sq_mind_a_vents_1, "sq_mind_a_vents_1", false, "")
    if sq == sq_mind_a_blight:
        return cw_17.gone(sq_mind_a_blight, "sq_mind_a_blight", false, "")
    if sq == sq_mind_a_blight_1:
        return cw_18.gone(sq_mind_a_blight_1, "sq_mind_a_blight_1", false, "")
    if sq == sq_mind_a_blight_2:
        return cw_19.gone(sq_mind_a_blight_2, "sq_mind_a_blight_2", false, "")
    if sq == sq_mind_a_blight_2a:
        return cw_20.gone(sq_mind_a_blight_2a, "sq_mind_a_blight_2a", false, "")
    if sq == sq_mind_a_blight_anchor:
        return cw_21.gone(sq_mind_a_blight_anchor, "sq_mind_a_blight_anchor", false, "")
    if sq == sq_mind_a_blight_1_anchor:
        return cw_22.gone(sq_mind_a_blight_1_anchor, "sq_mind_a_blight_1_anchor", false, "")
    if sq == sq_mind_a_blight_2_anchor:
        return cw_23.gone(sq_mind_a_blight_2_anchor, "sq_mind_a_blight_2_anchor", false, "")
    if sq == sq_mind_a_blight_2_anchor_named:
        return cw_24.gone(sq_mind_a_blight_2_anchor_named, "sq_mind_a_blight_2_anchor_named", false, "")
    if sq == sq_mind_a_blight_2_anchor_thrall:
        return cw_25.gone(sq_mind_a_blight_2_anchor_thrall, "sq_mind_a_blight_2_anchor_thrall", false, "")
    if sq == sq_mind_a_blight_2_anchor_named_thrall:
        return cw_26.gone(sq_mind_a_blight_2_anchor_named_thrall, "sq_mind_a_blight_2_anchor_named_thrall", false, "")
    if sq == sq_mind_a_blight_turrets:
        return cw_27.gone(sq_mind_a_blight_turrets, "sq_mind_a_blight_turrets", false, "")
    if sq == sq_mind_a_arc_hall:
        return cw_28.gone(sq_mind_a_arc_hall, "sq_mind_a_arc_hall", false, "")
    if sq == sq_mind_a_arc_hall_1:
        return cw_29.gone(sq_mind_a_arc_hall_1, "sq_mind_a_arc_hall_1", false, "")
    if sq == sq_mind_a_arc_hall_2:
        return cw_30.gone(sq_mind_a_arc_hall_2, "sq_mind_a_arc_hall_2", false, "")
    if sq == sq_mind_a_arc_hall_3:
        return cw_31.gone(sq_mind_a_arc_hall_3, "sq_mind_a_arc_hall_3", false, "")
    if sq == sq_mind_a_arc_hall_4:
        return cw_32.gone(sq_mind_a_arc_hall_4, "sq_mind_a_arc_hall_4", false, "")
    if sq == sq_mind_a_arc_hall_5:
        return cw_33.gone(sq_mind_a_arc_hall_5, "sq_mind_a_arc_hall_5", false, "")
    if sq == sq_mind_a_fallen:
        return cw_34.gone(sq_mind_a_fallen, "sq_mind_a_fallen", false, "")
    if sq == sq_mind_a_fallen_anchor:
        return cw_35.gone(sq_mind_a_fallen_anchor, "sq_mind_a_fallen_anchor", false, "")
    if sq == sq_mind_a_fallen_anchor_named:
        return cw_36.gone(sq_mind_a_fallen_anchor_named, "sq_mind_a_fallen_anchor_named", false, "")
    if sq == sq_mind_a_fallen_1:
        return cw_37.gone(sq_mind_a_fallen_1, "sq_mind_a_fallen_1", false, "")
    if sq == sq_mind_a_fallen_anchor_1:
        return cw_38.gone(sq_mind_a_fallen_anchor_1, "sq_mind_a_fallen_anchor_1", false, "")
    if sq == sq_mind_a_fallen_2:
        return cw_39.gone(sq_mind_a_fallen_2, "sq_mind_a_fallen_2", false, "")
    if sq == sq_mind_a_fallen_2a:
        return cw_40.gone(sq_mind_a_fallen_2a, "sq_mind_a_fallen_2a", false, "")
    if sq == sq_mind_a_fallen_3:
        return cw_41.gone(sq_mind_a_fallen_3, "sq_mind_a_fallen_3", false, "")
    if sq == sq_mind_a_fallen_3a:
        return cw_42.gone(sq_mind_a_fallen_3a, "sq_mind_a_fallen_3a", false, "")
    if sq == sq_mind_a_fallen_3b:
        return cw_43.gone(sq_mind_a_fallen_3b, "sq_mind_a_fallen_3b", false, "")
    if sq == sq_mind_a_fallen_3c:
        return cw_44.gone(sq_mind_a_fallen_3c, "sq_mind_a_fallen_3c", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_mind_a_fodder, "sq_mind_a_fodder", false, "") or held
        held = cw_1.observe(sq_mind_a_fodder_anchor, "sq_mind_a_fodder_anchor", false, "") or held
        held = cw_2.observe(sq_mind_a_fodder_1, "sq_mind_a_fodder_1", false, "") or held
        held = cw_3.observe(sq_mind_a_fodder_1a, "sq_mind_a_fodder_1a", false, "") or held
        held = cw_4.observe(sq_mind_a_fodder_1b, "sq_mind_a_fodder_1b", false, "") or held
        held = cw_5.observe(sq_mind_a_fodder_1_named, "sq_mind_a_fodder_1_named", false, "") or held
        held = cw_6.observe(sq_mind_a_fodder_anchor_1, "sq_mind_a_fodder_anchor_1", false, "") or held
        held = cw_7.observe(sq_mind_a_fodder_2, "sq_mind_a_fodder_2", false, "") or held
        held = cw_8.observe(sq_mind_a_fodder_2a, "sq_mind_a_fodder_2a", false, "") or held
        held = cw_9.observe(sq_mind_a_fodder_anchor_2, "sq_mind_a_fodder_anchor_2", false, "") or held
        held = cw_10.observe(sq_mind_a_fodder_3, "sq_mind_a_fodder_3", false, "") or held
        held = cw_11.observe(sq_mind_a_fodder_anchor_3, "sq_mind_a_fodder_anchor_3", false, "") or held
        held = cw_12.observe(sq_mind_a_fodder_4, "sq_mind_a_fodder_4", false, "") or held
        held = cw_13.observe(sq_mind_a_fodder_anchor_4, "sq_mind_a_fodder_anchor_4", false, "") or held
        held = cw_14.observe(sq_mind_a_hallway_shanks, "sq_mind_a_hallway_shanks", false, "") or held
        held = cw_15.observe(sq_mind_a_vents, "sq_mind_a_vents", false, "") or held
        held = cw_16.observe(sq_mind_a_vents_1, "sq_mind_a_vents_1", false, "") or held
        held = cw_17.observe(sq_mind_a_blight, "sq_mind_a_blight", false, "") or held
        held = cw_18.observe(sq_mind_a_blight_1, "sq_mind_a_blight_1", false, "") or held
        held = cw_19.observe(sq_mind_a_blight_2, "sq_mind_a_blight_2", false, "") or held
        held = cw_20.observe(sq_mind_a_blight_2a, "sq_mind_a_blight_2a", false, "") or held
        held = cw_21.observe(sq_mind_a_blight_anchor, "sq_mind_a_blight_anchor", false, "") or held
        held = cw_22.observe(sq_mind_a_blight_1_anchor, "sq_mind_a_blight_1_anchor", false, "") or held
        held = cw_23.observe(sq_mind_a_blight_2_anchor, "sq_mind_a_blight_2_anchor", false, "") or held
        held = cw_24.observe(sq_mind_a_blight_2_anchor_named, "sq_mind_a_blight_2_anchor_named", false, "") or held
        held = cw_25.observe(sq_mind_a_blight_2_anchor_thrall, "sq_mind_a_blight_2_anchor_thrall", false, "") or held
        held = cw_26.observe(sq_mind_a_blight_2_anchor_named_thrall, "sq_mind_a_blight_2_anchor_named_thrall", false, "") or held
        held = cw_27.observe(sq_mind_a_blight_turrets, "sq_mind_a_blight_turrets", false, "") or held
        held = cw_28.observe(sq_mind_a_arc_hall, "sq_mind_a_arc_hall", false, "") or held
        held = cw_29.observe(sq_mind_a_arc_hall_1, "sq_mind_a_arc_hall_1", false, "") or held
        held = cw_30.observe(sq_mind_a_arc_hall_2, "sq_mind_a_arc_hall_2", false, "") or held
        held = cw_31.observe(sq_mind_a_arc_hall_3, "sq_mind_a_arc_hall_3", false, "") or held
        held = cw_32.observe(sq_mind_a_arc_hall_4, "sq_mind_a_arc_hall_4", false, "") or held
        held = cw_33.observe(sq_mind_a_arc_hall_5, "sq_mind_a_arc_hall_5", false, "") or held
        held = cw_34.observe(sq_mind_a_fallen, "sq_mind_a_fallen", false, "") or held
        held = cw_35.observe(sq_mind_a_fallen_anchor, "sq_mind_a_fallen_anchor", false, "") or held
        held = cw_36.observe(sq_mind_a_fallen_anchor_named, "sq_mind_a_fallen_anchor_named", false, "") or held
        held = cw_37.observe(sq_mind_a_fallen_1, "sq_mind_a_fallen_1", false, "") or held
        held = cw_38.observe(sq_mind_a_fallen_anchor_1, "sq_mind_a_fallen_anchor_1", false, "") or held
        held = cw_39.observe(sq_mind_a_fallen_2, "sq_mind_a_fallen_2", false, "") or held
        held = cw_40.observe(sq_mind_a_fallen_2a, "sq_mind_a_fallen_2a", false, "") or held
        held = cw_41.observe(sq_mind_a_fallen_3, "sq_mind_a_fallen_3", false, "") or held
        held = cw_42.observe(sq_mind_a_fallen_3a, "sq_mind_a_fallen_3a", false, "") or held
        held = cw_43.observe(sq_mind_a_fallen_3b, "sq_mind_a_fallen_3b", false, "") or held
        held = cw_44.observe(sq_mind_a_fallen_3c, "sq_mind_a_fallen_3c", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_reliquary: no squad report from the game yet in this world: waits hold")

def place_group(squads):
    for sq in squads:
        carry_mark(sq)
        sq.place()

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

# Place a group and wait for it to be dead.
def fight(squads):
    place_group(squads)
    sleep_until(group_dead(squads))

def begin_fodder():
    sc_fodder.wake()

script sc_fodder():
    pt_sq_mind_a_fodder.reset()
    sleep_until(pt_sq_mind_a_fodder.is_triggered())
    fight([sq_mind_a_fodder, sq_mind_a_fodder_anchor, sq_mind_a_fodder_1, sq_mind_a_fodder_1a, sq_mind_a_fodder_1b, sq_mind_a_fodder_1_named, sq_mind_a_fodder_anchor_1, sq_mind_a_fodder_2, sq_mind_a_fodder_2a, sq_mind_a_fodder_anchor_2, sq_mind_a_fodder_3, sq_mind_a_fodder_anchor_3, sq_mind_a_fodder_4, sq_mind_a_fodder_anchor_4])
    fight([sq_mind_a_hallway_shanks, sq_mind_a_vents, sq_mind_a_vents_1])
    fodder_done = true

def fodder_cleared():
    return fodder_done

def begin_blight():
    sc_blight.wake()

script sc_blight():
    fight([sq_mind_a_blight, sq_mind_a_blight_1, sq_mind_a_blight_2, sq_mind_a_blight_2a, sq_mind_a_blight_anchor, sq_mind_a_blight_1_anchor, sq_mind_a_blight_2_anchor, sq_mind_a_blight_2_anchor_named, sq_mind_a_blight_2_anchor_thrall, sq_mind_a_blight_2_anchor_named_thrall, sq_mind_a_blight_turrets])
    fight([sq_mind_a_arc_hall, sq_mind_a_arc_hall_1, sq_mind_a_arc_hall_2, sq_mind_a_arc_hall_3, sq_mind_a_arc_hall_4, sq_mind_a_arc_hall_5])
    blight_done = true

def blight_cleared():
    return blight_done

def begin_fallen():
    sc_fallen.wake()

script sc_fallen():
    fight([sq_mind_a_fallen, sq_mind_a_fallen_anchor, sq_mind_a_fallen_anchor_named, sq_mind_a_fallen_1, sq_mind_a_fallen_anchor_1, sq_mind_a_fallen_2, sq_mind_a_fallen_2a, sq_mind_a_fallen_3, sq_mind_a_fallen_3a, sq_mind_a_fallen_3b, sq_mind_a_fallen_3c])
    fallen_done = true

def fallen_cleared():
    return fallen_done
