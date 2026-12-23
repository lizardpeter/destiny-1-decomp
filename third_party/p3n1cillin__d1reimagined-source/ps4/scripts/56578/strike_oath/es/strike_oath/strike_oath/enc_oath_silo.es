# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_oath\strike_oath\enc_oath_silo.es
#
# The silo: the encounter of phase_hubsilo and phase_boss, in the bundle enc_oath_silo (slice set
# 128). Four silo stages, each with its rooms (stage 1: three silo squads and five room squads;
# stage 4 the last silo squad and rooms 4 and 5), the boss (Korvik, squad sq_oath_boss member
# __korvik, and the blind ogre, sq_oath_boss_1 member __blind_ogre) with five add squads and
# fifteen add shank squads, and the scan object. The _b set of each stage is the Hive variant and
# is not written. Authored from the row names; which room goes with which silo stage is the number
# in its name, and the order inside a stage is ours. Not written: the chains, the ogre's
# invulnerability hop-on, the pheromone clouds, the nanite colonies, the seventeen doors
# (devices), the four boss points, the quarantine volume, the ammo drops and the squad groups (the
# rows list no children).

@activity_bundle("enc_oath_silo")
bool silo_done = false
bool boss_done = false
trigger_volume tv_silo2
player_trigger pt_silo2 bind(tv_silo2)
trigger_volume tv_silo3
player_trigger pt_silo3 bind(tv_silo3)
trigger_volume tv_silo4
player_trigger pt_silo4 bind(tv_silo4)
object o_scanogre
squad_member sq_oath_boss__korvik
squad_member sq_oath_boss_1__blind_ogre
squad sq_oath_silo1
squad sq_oath_silo1_1
squad sq_oath_silo1_2
squad sq_oath_room1
squad sq_oath_room1_1
squad sq_oath_room1_2
squad sq_oath_room1_3
squad sq_oath_room1_4
squad sq_oath_silo2
squad sq_oath_silo2_1
squad sq_oath_silo2_2
squad sq_oath_silo2_3
squad sq_oath_room2
squad sq_oath_room2_1
squad sq_oath_silo3
squad sq_oath_silo3_1
squad sq_oath_silo3_2
squad sq_oath_room3
squad sq_oath_room3_1
squad sq_oath_room3_2
squad sq_oath_room3_3
squad sq_oath_room3_4
squad sq_oath_room3_5
squad sq_oath_room3_6
squad sq_oath_silo4
squad sq_oath_silo4_1
squad sq_oath_room4
squad sq_oath_room4_1
squad sq_oath_room5
squad sq_oath_room5_1
squad sq_oath_room5_2
squad sq_oath_boss
squad sq_oath_boss_1
static_array<squad, 5> sq_oath_adds
static_array<squad, 15> sq_oath_addshank
interactable scan_use
strike_oath_squadwait cw_0
strike_oath_squadwait cw_1
strike_oath_squadwait cw_2
strike_oath_squadwait cw_3
strike_oath_squadwait cw_4
strike_oath_squadwait cw_5
strike_oath_squadwait cw_6
strike_oath_squadwait cw_7
strike_oath_squadwait cw_8
strike_oath_squadwait cw_9
strike_oath_squadwait cw_10
strike_oath_squadwait cw_11
strike_oath_squadwait cw_12
strike_oath_squadwait cw_13
strike_oath_squadwait cw_14
strike_oath_squadwait cw_15
strike_oath_squadwait cw_16
strike_oath_squadwait cw_17
strike_oath_squadwait cw_18
strike_oath_squadwait cw_19
strike_oath_squadwait cw_20
strike_oath_squadwait cw_21
strike_oath_squadwait cw_22
strike_oath_squadwait cw_23
strike_oath_squadwait cw_24
strike_oath_squadwait cw_25
strike_oath_squadwait cw_26
strike_oath_squadwait cw_27
strike_oath_squadwait cw_28
strike_oath_squadwait cw_29
strike_oath_squadwait cw_30
strike_oath_squadwait cw_31
strike_oath_squadwait cw_32
strike_oath_squadwait cw_33
strike_oath_squadwait cw_34
strike_oath_squadwait cw_35
strike_oath_squadwait cw_36
strike_oath_squadwait cw_37
strike_oath_squadwait cw_38
strike_oath_squadwait cw_39
strike_oath_squadwait cw_40
strike_oath_squadwait cw_41
strike_oath_squadwait cw_42
strike_oath_squadwait cw_43
strike_oath_squadwait cw_44
strike_oath_squadwait cw_45
strike_oath_squadwait cw_46
strike_oath_squadwait cw_47
strike_oath_squadwait cw_48
strike_oath_squadwait cw_49
strike_oath_squadwait cw_50

def arm_squad(sq):
    pass

# The wait on a squad (ours, see strike_oath_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_oath_silo1:
        cw_0.mark()
    if sq == sq_oath_silo1_1:
        cw_1.mark()
    if sq == sq_oath_silo1_2:
        cw_2.mark()
    if sq == sq_oath_room1:
        cw_3.mark()
    if sq == sq_oath_room1_1:
        cw_4.mark()
    if sq == sq_oath_room1_2:
        cw_5.mark()
    if sq == sq_oath_room1_3:
        cw_6.mark()
    if sq == sq_oath_room1_4:
        cw_7.mark()
    if sq == sq_oath_silo2:
        cw_8.mark()
    if sq == sq_oath_silo2_1:
        cw_9.mark()
    if sq == sq_oath_silo2_2:
        cw_10.mark()
    if sq == sq_oath_silo2_3:
        cw_11.mark()
    if sq == sq_oath_room2:
        cw_12.mark()
    if sq == sq_oath_room2_1:
        cw_13.mark()
    if sq == sq_oath_silo3:
        cw_14.mark()
    if sq == sq_oath_silo3_1:
        cw_15.mark()
    if sq == sq_oath_silo3_2:
        cw_16.mark()
    if sq == sq_oath_room3:
        cw_17.mark()
    if sq == sq_oath_room3_1:
        cw_18.mark()
    if sq == sq_oath_room3_2:
        cw_19.mark()
    if sq == sq_oath_room3_3:
        cw_20.mark()
    if sq == sq_oath_room3_4:
        cw_21.mark()
    if sq == sq_oath_room3_5:
        cw_22.mark()
    if sq == sq_oath_room3_6:
        cw_23.mark()
    if sq == sq_oath_silo4:
        cw_24.mark()
    if sq == sq_oath_silo4_1:
        cw_25.mark()
    if sq == sq_oath_room4:
        cw_26.mark()
    if sq == sq_oath_room4_1:
        cw_27.mark()
    if sq == sq_oath_room5:
        cw_28.mark()
    if sq == sq_oath_room5_1:
        cw_29.mark()
    if sq == sq_oath_room5_2:
        cw_30.mark()
    if sq == sq_oath_adds[0]:
        cw_31.mark()
    if sq == sq_oath_adds[1]:
        cw_32.mark()
    if sq == sq_oath_adds[2]:
        cw_33.mark()
    if sq == sq_oath_adds[3]:
        cw_34.mark()
    if sq == sq_oath_adds[4]:
        cw_35.mark()
    if sq == sq_oath_addshank[0]:
        cw_36.mark()
    if sq == sq_oath_addshank[1]:
        cw_37.mark()
    if sq == sq_oath_addshank[2]:
        cw_38.mark()
    if sq == sq_oath_addshank[3]:
        cw_39.mark()
    if sq == sq_oath_addshank[4]:
        cw_40.mark()
    if sq == sq_oath_addshank[5]:
        cw_41.mark()
    if sq == sq_oath_addshank[6]:
        cw_42.mark()
    if sq == sq_oath_addshank[7]:
        cw_43.mark()
    if sq == sq_oath_addshank[8]:
        cw_44.mark()
    if sq == sq_oath_addshank[9]:
        cw_45.mark()
    if sq == sq_oath_addshank[10]:
        cw_46.mark()
    if sq == sq_oath_addshank[11]:
        cw_47.mark()
    if sq == sq_oath_addshank[12]:
        cw_48.mark()
    if sq == sq_oath_addshank[13]:
        cw_49.mark()
    if sq == sq_oath_addshank[14]:
        cw_50.mark()
    pass

def squad_gone(sq):
    if sq == sq_oath_silo1:
        return cw_0.gone(sq_oath_silo1, "sq_oath_silo1", false, "")
    if sq == sq_oath_silo1_1:
        return cw_1.gone(sq_oath_silo1_1, "sq_oath_silo1_1", false, "")
    if sq == sq_oath_silo1_2:
        return cw_2.gone(sq_oath_silo1_2, "sq_oath_silo1_2", false, "")
    if sq == sq_oath_room1:
        return cw_3.gone(sq_oath_room1, "sq_oath_room1", false, "")
    if sq == sq_oath_room1_1:
        return cw_4.gone(sq_oath_room1_1, "sq_oath_room1_1", false, "")
    if sq == sq_oath_room1_2:
        return cw_5.gone(sq_oath_room1_2, "sq_oath_room1_2", false, "")
    if sq == sq_oath_room1_3:
        return cw_6.gone(sq_oath_room1_3, "sq_oath_room1_3", false, "")
    if sq == sq_oath_room1_4:
        return cw_7.gone(sq_oath_room1_4, "sq_oath_room1_4", false, "")
    if sq == sq_oath_silo2:
        return cw_8.gone(sq_oath_silo2, "sq_oath_silo2", false, "")
    if sq == sq_oath_silo2_1:
        return cw_9.gone(sq_oath_silo2_1, "sq_oath_silo2_1", false, "")
    if sq == sq_oath_silo2_2:
        return cw_10.gone(sq_oath_silo2_2, "sq_oath_silo2_2", false, "")
    if sq == sq_oath_silo2_3:
        return cw_11.gone(sq_oath_silo2_3, "sq_oath_silo2_3", false, "")
    if sq == sq_oath_room2:
        return cw_12.gone(sq_oath_room2, "sq_oath_room2", false, "")
    if sq == sq_oath_room2_1:
        return cw_13.gone(sq_oath_room2_1, "sq_oath_room2_1", false, "")
    if sq == sq_oath_silo3:
        return cw_14.gone(sq_oath_silo3, "sq_oath_silo3", false, "")
    if sq == sq_oath_silo3_1:
        return cw_15.gone(sq_oath_silo3_1, "sq_oath_silo3_1", false, "")
    if sq == sq_oath_silo3_2:
        return cw_16.gone(sq_oath_silo3_2, "sq_oath_silo3_2", false, "")
    if sq == sq_oath_room3:
        return cw_17.gone(sq_oath_room3, "sq_oath_room3", false, "")
    if sq == sq_oath_room3_1:
        return cw_18.gone(sq_oath_room3_1, "sq_oath_room3_1", false, "")
    if sq == sq_oath_room3_2:
        return cw_19.gone(sq_oath_room3_2, "sq_oath_room3_2", false, "")
    if sq == sq_oath_room3_3:
        return cw_20.gone(sq_oath_room3_3, "sq_oath_room3_3", false, "")
    if sq == sq_oath_room3_4:
        return cw_21.gone(sq_oath_room3_4, "sq_oath_room3_4", false, "")
    if sq == sq_oath_room3_5:
        return cw_22.gone(sq_oath_room3_5, "sq_oath_room3_5", false, "")
    if sq == sq_oath_room3_6:
        return cw_23.gone(sq_oath_room3_6, "sq_oath_room3_6", false, "")
    if sq == sq_oath_silo4:
        return cw_24.gone(sq_oath_silo4, "sq_oath_silo4", false, "")
    if sq == sq_oath_silo4_1:
        return cw_25.gone(sq_oath_silo4_1, "sq_oath_silo4_1", false, "")
    if sq == sq_oath_room4:
        return cw_26.gone(sq_oath_room4, "sq_oath_room4", false, "")
    if sq == sq_oath_room4_1:
        return cw_27.gone(sq_oath_room4_1, "sq_oath_room4_1", false, "")
    if sq == sq_oath_room5:
        return cw_28.gone(sq_oath_room5, "sq_oath_room5", false, "")
    if sq == sq_oath_room5_1:
        return cw_29.gone(sq_oath_room5_1, "sq_oath_room5_1", false, "")
    if sq == sq_oath_room5_2:
        return cw_30.gone(sq_oath_room5_2, "sq_oath_room5_2", false, "")
    if sq == sq_oath_adds[0]:
        return cw_31.gone(sq_oath_adds[0], "sq_oath_adds[0]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_adds[1]:
        return cw_32.gone(sq_oath_adds[1], "sq_oath_adds[1]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_adds[2]:
        return cw_33.gone(sq_oath_adds[2], "sq_oath_adds[2]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_adds[3]:
        return cw_34.gone(sq_oath_adds[3], "sq_oath_adds[3]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_adds[4]:
        return cw_35.gone(sq_oath_adds[4], "sq_oath_adds[4]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[0]:
        return cw_36.gone(sq_oath_addshank[0], "sq_oath_addshank[0]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[1]:
        return cw_37.gone(sq_oath_addshank[1], "sq_oath_addshank[1]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[2]:
        return cw_38.gone(sq_oath_addshank[2], "sq_oath_addshank[2]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[3]:
        return cw_39.gone(sq_oath_addshank[3], "sq_oath_addshank[3]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[4]:
        return cw_40.gone(sq_oath_addshank[4], "sq_oath_addshank[4]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[5]:
        return cw_41.gone(sq_oath_addshank[5], "sq_oath_addshank[5]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[6]:
        return cw_42.gone(sq_oath_addshank[6], "sq_oath_addshank[6]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[7]:
        return cw_43.gone(sq_oath_addshank[7], "sq_oath_addshank[7]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[8]:
        return cw_44.gone(sq_oath_addshank[8], "sq_oath_addshank[8]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[9]:
        return cw_45.gone(sq_oath_addshank[9], "sq_oath_addshank[9]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[10]:
        return cw_46.gone(sq_oath_addshank[10], "sq_oath_addshank[10]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[11]:
        return cw_47.gone(sq_oath_addshank[11], "sq_oath_addshank[11]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[12]:
        return cw_48.gone(sq_oath_addshank[12], "sq_oath_addshank[12]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[13]:
        return cw_49.gone(sq_oath_addshank[13], "sq_oath_addshank[13]", true, "in the last fight of this world, before its end")
    if sq == sq_oath_addshank[14]:
        return cw_50.gone(sq_oath_addshank[14], "sq_oath_addshank[14]", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_oath_silo1, "sq_oath_silo1", false, "") or held
        held = cw_1.observe(sq_oath_silo1_1, "sq_oath_silo1_1", false, "") or held
        held = cw_2.observe(sq_oath_silo1_2, "sq_oath_silo1_2", false, "") or held
        held = cw_3.observe(sq_oath_room1, "sq_oath_room1", false, "") or held
        held = cw_4.observe(sq_oath_room1_1, "sq_oath_room1_1", false, "") or held
        held = cw_5.observe(sq_oath_room1_2, "sq_oath_room1_2", false, "") or held
        held = cw_6.observe(sq_oath_room1_3, "sq_oath_room1_3", false, "") or held
        held = cw_7.observe(sq_oath_room1_4, "sq_oath_room1_4", false, "") or held
        held = cw_8.observe(sq_oath_silo2, "sq_oath_silo2", false, "") or held
        held = cw_9.observe(sq_oath_silo2_1, "sq_oath_silo2_1", false, "") or held
        held = cw_10.observe(sq_oath_silo2_2, "sq_oath_silo2_2", false, "") or held
        held = cw_11.observe(sq_oath_silo2_3, "sq_oath_silo2_3", false, "") or held
        held = cw_12.observe(sq_oath_room2, "sq_oath_room2", false, "") or held
        held = cw_13.observe(sq_oath_room2_1, "sq_oath_room2_1", false, "") or held
        held = cw_14.observe(sq_oath_silo3, "sq_oath_silo3", false, "") or held
        held = cw_15.observe(sq_oath_silo3_1, "sq_oath_silo3_1", false, "") or held
        held = cw_16.observe(sq_oath_silo3_2, "sq_oath_silo3_2", false, "") or held
        held = cw_17.observe(sq_oath_room3, "sq_oath_room3", false, "") or held
        held = cw_18.observe(sq_oath_room3_1, "sq_oath_room3_1", false, "") or held
        held = cw_19.observe(sq_oath_room3_2, "sq_oath_room3_2", false, "") or held
        held = cw_20.observe(sq_oath_room3_3, "sq_oath_room3_3", false, "") or held
        held = cw_21.observe(sq_oath_room3_4, "sq_oath_room3_4", false, "") or held
        held = cw_22.observe(sq_oath_room3_5, "sq_oath_room3_5", false, "") or held
        held = cw_23.observe(sq_oath_room3_6, "sq_oath_room3_6", false, "") or held
        held = cw_24.observe(sq_oath_silo4, "sq_oath_silo4", false, "") or held
        held = cw_25.observe(sq_oath_silo4_1, "sq_oath_silo4_1", false, "") or held
        held = cw_26.observe(sq_oath_room4, "sq_oath_room4", false, "") or held
        held = cw_27.observe(sq_oath_room4_1, "sq_oath_room4_1", false, "") or held
        held = cw_28.observe(sq_oath_room5, "sq_oath_room5", false, "") or held
        held = cw_29.observe(sq_oath_room5_1, "sq_oath_room5_1", false, "") or held
        held = cw_30.observe(sq_oath_room5_2, "sq_oath_room5_2", false, "") or held
        held = cw_31.observe(sq_oath_adds[0], "sq_oath_adds[0]", true, "in the last fight of this world, before its end") or held
        held = cw_32.observe(sq_oath_adds[1], "sq_oath_adds[1]", true, "in the last fight of this world, before its end") or held
        held = cw_33.observe(sq_oath_adds[2], "sq_oath_adds[2]", true, "in the last fight of this world, before its end") or held
        held = cw_34.observe(sq_oath_adds[3], "sq_oath_adds[3]", true, "in the last fight of this world, before its end") or held
        held = cw_35.observe(sq_oath_adds[4], "sq_oath_adds[4]", true, "in the last fight of this world, before its end") or held
        held = cw_36.observe(sq_oath_addshank[0], "sq_oath_addshank[0]", true, "in the last fight of this world, before its end") or held
        held = cw_37.observe(sq_oath_addshank[1], "sq_oath_addshank[1]", true, "in the last fight of this world, before its end") or held
        held = cw_38.observe(sq_oath_addshank[2], "sq_oath_addshank[2]", true, "in the last fight of this world, before its end") or held
        held = cw_39.observe(sq_oath_addshank[3], "sq_oath_addshank[3]", true, "in the last fight of this world, before its end") or held
        held = cw_40.observe(sq_oath_addshank[4], "sq_oath_addshank[4]", true, "in the last fight of this world, before its end") or held
        held = cw_41.observe(sq_oath_addshank[5], "sq_oath_addshank[5]", true, "in the last fight of this world, before its end") or held
        held = cw_42.observe(sq_oath_addshank[6], "sq_oath_addshank[6]", true, "in the last fight of this world, before its end") or held
        held = cw_43.observe(sq_oath_addshank[7], "sq_oath_addshank[7]", true, "in the last fight of this world, before its end") or held
        held = cw_44.observe(sq_oath_addshank[8], "sq_oath_addshank[8]", true, "in the last fight of this world, before its end") or held
        held = cw_45.observe(sq_oath_addshank[9], "sq_oath_addshank[9]", true, "in the last fight of this world, before its end") or held
        held = cw_46.observe(sq_oath_addshank[10], "sq_oath_addshank[10]", true, "in the last fight of this world, before its end") or held
        held = cw_47.observe(sq_oath_addshank[11], "sq_oath_addshank[11]", true, "in the last fight of this world, before its end") or held
        held = cw_48.observe(sq_oath_addshank[12], "sq_oath_addshank[12]", true, "in the last fight of this world, before its end") or held
        held = cw_49.observe(sq_oath_addshank[13], "sq_oath_addshank[13]", true, "in the last fight of this world, before its end") or held
        held = cw_50.observe(sq_oath_addshank[14], "sq_oath_addshank[14]", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("strike_oath: no squad report from the game yet in this world: waits hold")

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

def user_import():
    scan_use.import_only_bind(o_scanogre)

def begin_silo():
    sc_silo.wake()

script sc_silo():
    # Armed when the scene starts, not after the fights before it: a trigger the party passed during an
    # earlier fight stays fired, so a group that waits on it is placed. Ours, inferred from tester runs
    # (a phase that never ended behind a fight); the trigger rows say nothing about the order.
    pt_silo2.reset()
    pt_silo3.reset()
    pt_silo4.reset()
    fight([sq_oath_silo1, sq_oath_silo1_1, sq_oath_silo1_2, sq_oath_room1, sq_oath_room1_1, sq_oath_room1_2, sq_oath_room1_3, sq_oath_room1_4], [])
    sleep_until(pt_silo2.is_triggered())
    fight([sq_oath_silo2, sq_oath_silo2_1, sq_oath_silo2_2, sq_oath_silo2_3, sq_oath_room2, sq_oath_room2_1], [])
    sleep_until(pt_silo3.is_triggered())
    fight([sq_oath_silo3, sq_oath_silo3_1, sq_oath_silo3_2, sq_oath_room3, sq_oath_room3_1, sq_oath_room3_2, sq_oath_room3_3, sq_oath_room3_4, sq_oath_room3_5, sq_oath_room3_6], [])
    sleep_until(pt_silo4.is_triggered())
    fight([sq_oath_silo4, sq_oath_silo4_1, sq_oath_room4, sq_oath_room4_1, sq_oath_room5, sq_oath_room5_1, sq_oath_room5_2], [])
    silo_done = true

def silo_cleared():
    return silo_done

def arm_scan():
    o_scanogre.create()
    scan_use.enable_all_players()

def scanned():
    return scan_use.is_active()

def begin_boss():
    sc_boss.wake()

script sc_boss():
    place_squads([sq_oath_boss, sq_oath_boss_1], [sq_oath_adds, sq_oath_addshank])
    wait_fall(sq_oath_boss__korvik)
    wait_fall(sq_oath_boss_1__blind_ogre)
    sleep_until(squads_dead([], [sq_oath_adds, sq_oath_addshank]))
    boss_done = true

def boss_cleared():
    return boss_done
