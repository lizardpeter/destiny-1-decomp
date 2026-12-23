# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_fireworks\mission_fireworks\bundle_5a332d63.es
#
# The hill: the bundle 0x5a332d63 (the world's one slice set; no name found for it). Written: the
# seven heavy ammunition objects and the Gjallarhorn prop, and the squads in groups by their names
# (the approach: scouts, snipers, pikes, guards; the defend: the right, centre, centre melee and
# left waves with their three skiffs; the finale: two spider tanks with their shanks, four pikes,
# two tank-dropping skiffs and the tower's exploders and fodder). The groups, the order and which
# phase places which are ours (inferred from the names and the export's enemy objectives). Not
# written: the six enemy objectives, the squad members (pilots and tanks), the two skiff
# passengers, the path points of the skiffs (cps_*), the squad groups (sg_*), the firing areas and
# influencer sets: nothing says what places them.

@activity_bundle(0x5a332d63)
bool approach_done = false
bool defend_done = false
bool finale_done = false
static_array<object, 7> o_heavy
object o_gjallarhorn_prop
squad sq_scouts_1
squad sq_scouts_2
squad sq_scouts_3
squad sq_airplane_scouts_1
squad sq_airplane_scouts_2
squad sq_airplane_scouts_3
squad sq_depot_scouts_1
squad sq_depot_scouts_2
squad sq_depot_scouts_3
squad sq_highway_snipers
squad sq_pikes_right
squad sq_pikes_left
squad sq_bridge_guards
squad sq_base_guards_1
squad sq_base_guards_2
squad sq_tower_ledge
squad sq_tower_snipers
squad sq_tower_front
squad sq_skiff_defend_right
squad sq_right_drop_1
squad sq_right_drop_2
squad sq_right_drop_3
squad sq_right_drop_4
squad sq_right_drop_5
squad sq_right_drop_6
squad sq_right_depot_1
squad sq_right_depot_2
squad sq_right_depot_3
squad sq_right_depot_4
squad sq_right_depot_5
squad sq_right_depot_6
squad sq_skiff_defend_center
squad sq_center_drop_1
squad sq_center_drop_2
squad sq_center_drop_3
squad sq_center_drop_4
squad sq_center_drop_5
squad sq_center_drop_6
squad sq_center_tower_1
squad sq_center_tower_2
squad sq_center_tower_3
squad sq_center_tower_4
squad sq_center_tower_5
squad sq_center_tower_6
squad sq_tower_melee
squad sq_clearing_melee
squad sq_skiff_defend_left
squad sq_left_drop_1
squad sq_left_drop_2
squad sq_left_drop_3
squad sq_left_drop_4
squad sq_left_drop_5
squad sq_left_drop_6
squad sq_left_tower_1
squad sq_left_tower_2
squad sq_left_tower_3
squad sq_left_tower_4
squad sq_left_tower_5
squad sq_left_tower_6
squad sq_spidertank_1
squad sq_spidertank_2
squad sq_spidertank_shanks_1
squad sq_spidertank_shanks_2
squad sq_pike_1
squad sq_pike_2
squad sq_pike_3
squad sq_pike_4
squad sq_skiff_tank_dropper_1
squad sq_skiff_tank_dropper_2
squad sq_tower_exploders_1
squad sq_tower_exploders_2
squad sq_tower_fodder_1
squad sq_tower_fodder_2
mission_fireworks_squadwait cw_0
mission_fireworks_squadwait cw_1
mission_fireworks_squadwait cw_2
mission_fireworks_squadwait cw_3
mission_fireworks_squadwait cw_4
mission_fireworks_squadwait cw_5
mission_fireworks_squadwait cw_6
mission_fireworks_squadwait cw_7
mission_fireworks_squadwait cw_8
mission_fireworks_squadwait cw_9
mission_fireworks_squadwait cw_10
mission_fireworks_squadwait cw_11
mission_fireworks_squadwait cw_12
mission_fireworks_squadwait cw_13
mission_fireworks_squadwait cw_14
mission_fireworks_squadwait cw_15
mission_fireworks_squadwait cw_16
mission_fireworks_squadwait cw_17
mission_fireworks_squadwait cw_18
mission_fireworks_squadwait cw_19
mission_fireworks_squadwait cw_20
mission_fireworks_squadwait cw_21
mission_fireworks_squadwait cw_22
mission_fireworks_squadwait cw_23
mission_fireworks_squadwait cw_24
mission_fireworks_squadwait cw_25
mission_fireworks_squadwait cw_26
mission_fireworks_squadwait cw_27
mission_fireworks_squadwait cw_28
mission_fireworks_squadwait cw_29
mission_fireworks_squadwait cw_30
mission_fireworks_squadwait cw_31
mission_fireworks_squadwait cw_32
mission_fireworks_squadwait cw_33
mission_fireworks_squadwait cw_34
mission_fireworks_squadwait cw_35
mission_fireworks_squadwait cw_36
mission_fireworks_squadwait cw_37
mission_fireworks_squadwait cw_38
mission_fireworks_squadwait cw_39
mission_fireworks_squadwait cw_40
mission_fireworks_squadwait cw_41
mission_fireworks_squadwait cw_42
mission_fireworks_squadwait cw_43
mission_fireworks_squadwait cw_44
mission_fireworks_squadwait cw_45
mission_fireworks_squadwait cw_46
mission_fireworks_squadwait cw_47
mission_fireworks_squadwait cw_48
mission_fireworks_squadwait cw_49
mission_fireworks_squadwait cw_50
mission_fireworks_squadwait cw_51
mission_fireworks_squadwait cw_52
mission_fireworks_squadwait cw_53
mission_fireworks_squadwait cw_54
mission_fireworks_squadwait cw_55
mission_fireworks_squadwait cw_56
mission_fireworks_squadwait cw_57
mission_fireworks_squadwait cw_58
mission_fireworks_squadwait cw_59
mission_fireworks_squadwait cw_60
mission_fireworks_squadwait cw_61
mission_fireworks_squadwait cw_62
mission_fireworks_squadwait cw_63
mission_fireworks_squadwait cw_64
mission_fireworks_squadwait cw_65
mission_fireworks_squadwait cw_66
mission_fireworks_squadwait cw_67
mission_fireworks_squadwait cw_68
mission_fireworks_squadwait cw_69
mission_fireworks_squadwait cw_70
mission_fireworks_squadwait cw_71
mission_fireworks_squadwait cw_72

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_fireworks_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_scouts_1:
        cw_0.mark()
    if sq == sq_scouts_2:
        cw_1.mark()
    if sq == sq_scouts_3:
        cw_2.mark()
    if sq == sq_airplane_scouts_1:
        cw_3.mark()
    if sq == sq_airplane_scouts_2:
        cw_4.mark()
    if sq == sq_airplane_scouts_3:
        cw_5.mark()
    if sq == sq_depot_scouts_1:
        cw_6.mark()
    if sq == sq_depot_scouts_2:
        cw_7.mark()
    if sq == sq_depot_scouts_3:
        cw_8.mark()
    if sq == sq_highway_snipers:
        cw_9.mark()
    if sq == sq_pikes_right:
        cw_10.mark()
    if sq == sq_pikes_left:
        cw_11.mark()
    if sq == sq_bridge_guards:
        cw_12.mark()
    if sq == sq_base_guards_1:
        cw_13.mark()
    if sq == sq_base_guards_2:
        cw_14.mark()
    if sq == sq_tower_ledge:
        cw_15.mark()
    if sq == sq_tower_snipers:
        cw_16.mark()
    if sq == sq_tower_front:
        cw_17.mark()
    if sq == sq_skiff_defend_right:
        cw_18.mark()
    if sq == sq_right_drop_1:
        cw_19.mark()
    if sq == sq_right_drop_2:
        cw_20.mark()
    if sq == sq_right_drop_3:
        cw_21.mark()
    if sq == sq_right_drop_4:
        cw_22.mark()
    if sq == sq_right_drop_5:
        cw_23.mark()
    if sq == sq_right_drop_6:
        cw_24.mark()
    if sq == sq_right_depot_1:
        cw_25.mark()
    if sq == sq_right_depot_2:
        cw_26.mark()
    if sq == sq_right_depot_3:
        cw_27.mark()
    if sq == sq_right_depot_4:
        cw_28.mark()
    if sq == sq_right_depot_5:
        cw_29.mark()
    if sq == sq_right_depot_6:
        cw_30.mark()
    if sq == sq_skiff_defend_center:
        cw_31.mark()
    if sq == sq_center_drop_1:
        cw_32.mark()
    if sq == sq_center_drop_2:
        cw_33.mark()
    if sq == sq_center_drop_3:
        cw_34.mark()
    if sq == sq_center_drop_4:
        cw_35.mark()
    if sq == sq_center_drop_5:
        cw_36.mark()
    if sq == sq_center_drop_6:
        cw_37.mark()
    if sq == sq_center_tower_1:
        cw_38.mark()
    if sq == sq_center_tower_2:
        cw_39.mark()
    if sq == sq_center_tower_3:
        cw_40.mark()
    if sq == sq_center_tower_4:
        cw_41.mark()
    if sq == sq_center_tower_5:
        cw_42.mark()
    if sq == sq_center_tower_6:
        cw_43.mark()
    if sq == sq_tower_melee:
        cw_44.mark()
    if sq == sq_clearing_melee:
        cw_45.mark()
    if sq == sq_skiff_defend_left:
        cw_46.mark()
    if sq == sq_left_drop_1:
        cw_47.mark()
    if sq == sq_left_drop_2:
        cw_48.mark()
    if sq == sq_left_drop_3:
        cw_49.mark()
    if sq == sq_left_drop_4:
        cw_50.mark()
    if sq == sq_left_drop_5:
        cw_51.mark()
    if sq == sq_left_drop_6:
        cw_52.mark()
    if sq == sq_left_tower_1:
        cw_53.mark()
    if sq == sq_left_tower_2:
        cw_54.mark()
    if sq == sq_left_tower_3:
        cw_55.mark()
    if sq == sq_left_tower_4:
        cw_56.mark()
    if sq == sq_left_tower_5:
        cw_57.mark()
    if sq == sq_left_tower_6:
        cw_58.mark()
    if sq == sq_spidertank_1:
        cw_59.mark()
    if sq == sq_spidertank_2:
        cw_60.mark()
    if sq == sq_spidertank_shanks_1:
        cw_61.mark()
    if sq == sq_spidertank_shanks_2:
        cw_62.mark()
    if sq == sq_pike_1:
        cw_63.mark()
    if sq == sq_pike_2:
        cw_64.mark()
    if sq == sq_pike_3:
        cw_65.mark()
    if sq == sq_pike_4:
        cw_66.mark()
    if sq == sq_skiff_tank_dropper_1:
        cw_67.mark()
    if sq == sq_skiff_tank_dropper_2:
        cw_68.mark()
    if sq == sq_tower_exploders_1:
        cw_69.mark()
    if sq == sq_tower_exploders_2:
        cw_70.mark()
    if sq == sq_tower_fodder_1:
        cw_71.mark()
    if sq == sq_tower_fodder_2:
        cw_72.mark()
    pass

def squad_gone(sq):
    if sq == sq_scouts_1:
        return cw_0.gone(sq_scouts_1, "sq_scouts_1", false, "")
    if sq == sq_scouts_2:
        return cw_1.gone(sq_scouts_2, "sq_scouts_2", false, "")
    if sq == sq_scouts_3:
        return cw_2.gone(sq_scouts_3, "sq_scouts_3", false, "")
    if sq == sq_airplane_scouts_1:
        return cw_3.gone(sq_airplane_scouts_1, "sq_airplane_scouts_1", false, "")
    if sq == sq_airplane_scouts_2:
        return cw_4.gone(sq_airplane_scouts_2, "sq_airplane_scouts_2", false, "")
    if sq == sq_airplane_scouts_3:
        return cw_5.gone(sq_airplane_scouts_3, "sq_airplane_scouts_3", false, "")
    if sq == sq_depot_scouts_1:
        return cw_6.gone(sq_depot_scouts_1, "sq_depot_scouts_1", false, "")
    if sq == sq_depot_scouts_2:
        return cw_7.gone(sq_depot_scouts_2, "sq_depot_scouts_2", false, "")
    if sq == sq_depot_scouts_3:
        return cw_8.gone(sq_depot_scouts_3, "sq_depot_scouts_3", false, "")
    if sq == sq_highway_snipers:
        return cw_9.gone(sq_highway_snipers, "sq_highway_snipers", false, "")
    if sq == sq_pikes_right:
        return cw_10.gone(sq_pikes_right, "sq_pikes_right", false, "")
    if sq == sq_pikes_left:
        return cw_11.gone(sq_pikes_left, "sq_pikes_left", false, "")
    if sq == sq_bridge_guards:
        return cw_12.gone(sq_bridge_guards, "sq_bridge_guards", false, "")
    if sq == sq_base_guards_1:
        return cw_13.gone(sq_base_guards_1, "sq_base_guards_1", false, "")
    if sq == sq_base_guards_2:
        return cw_14.gone(sq_base_guards_2, "sq_base_guards_2", false, "")
    if sq == sq_tower_ledge:
        return cw_15.gone(sq_tower_ledge, "sq_tower_ledge", false, "")
    if sq == sq_tower_snipers:
        return cw_16.gone(sq_tower_snipers, "sq_tower_snipers", false, "")
    if sq == sq_tower_front:
        return cw_17.gone(sq_tower_front, "sq_tower_front", false, "")
    if sq == sq_skiff_defend_right:
        return cw_18.skip("sq_skiff_defend_right")
    if sq == sq_right_drop_1:
        return cw_19.gone(sq_right_drop_1, "sq_right_drop_1", false, "")
    if sq == sq_right_drop_2:
        return cw_20.gone(sq_right_drop_2, "sq_right_drop_2", false, "")
    if sq == sq_right_drop_3:
        return cw_21.gone(sq_right_drop_3, "sq_right_drop_3", false, "")
    if sq == sq_right_drop_4:
        return cw_22.gone(sq_right_drop_4, "sq_right_drop_4", false, "")
    if sq == sq_right_drop_5:
        return cw_23.gone(sq_right_drop_5, "sq_right_drop_5", false, "")
    if sq == sq_right_drop_6:
        return cw_24.gone(sq_right_drop_6, "sq_right_drop_6", false, "")
    if sq == sq_right_depot_1:
        return cw_25.gone(sq_right_depot_1, "sq_right_depot_1", false, "")
    if sq == sq_right_depot_2:
        return cw_26.gone(sq_right_depot_2, "sq_right_depot_2", false, "")
    if sq == sq_right_depot_3:
        return cw_27.gone(sq_right_depot_3, "sq_right_depot_3", false, "")
    if sq == sq_right_depot_4:
        return cw_28.gone(sq_right_depot_4, "sq_right_depot_4", false, "")
    if sq == sq_right_depot_5:
        return cw_29.gone(sq_right_depot_5, "sq_right_depot_5", false, "")
    if sq == sq_right_depot_6:
        return cw_30.gone(sq_right_depot_6, "sq_right_depot_6", false, "")
    if sq == sq_skiff_defend_center:
        return cw_31.skip("sq_skiff_defend_center")
    if sq == sq_center_drop_1:
        return cw_32.gone(sq_center_drop_1, "sq_center_drop_1", false, "")
    if sq == sq_center_drop_2:
        return cw_33.gone(sq_center_drop_2, "sq_center_drop_2", false, "")
    if sq == sq_center_drop_3:
        return cw_34.gone(sq_center_drop_3, "sq_center_drop_3", false, "")
    if sq == sq_center_drop_4:
        return cw_35.gone(sq_center_drop_4, "sq_center_drop_4", false, "")
    if sq == sq_center_drop_5:
        return cw_36.gone(sq_center_drop_5, "sq_center_drop_5", false, "")
    if sq == sq_center_drop_6:
        return cw_37.gone(sq_center_drop_6, "sq_center_drop_6", false, "")
    if sq == sq_center_tower_1:
        return cw_38.gone(sq_center_tower_1, "sq_center_tower_1", false, "")
    if sq == sq_center_tower_2:
        return cw_39.gone(sq_center_tower_2, "sq_center_tower_2", false, "")
    if sq == sq_center_tower_3:
        return cw_40.gone(sq_center_tower_3, "sq_center_tower_3", false, "")
    if sq == sq_center_tower_4:
        return cw_41.gone(sq_center_tower_4, "sq_center_tower_4", false, "")
    if sq == sq_center_tower_5:
        return cw_42.gone(sq_center_tower_5, "sq_center_tower_5", false, "")
    if sq == sq_center_tower_6:
        return cw_43.gone(sq_center_tower_6, "sq_center_tower_6", false, "")
    if sq == sq_tower_melee:
        return cw_44.gone(sq_tower_melee, "sq_tower_melee", false, "")
    if sq == sq_clearing_melee:
        return cw_45.gone(sq_clearing_melee, "sq_clearing_melee", false, "")
    if sq == sq_skiff_defend_left:
        return cw_46.skip("sq_skiff_defend_left")
    if sq == sq_left_drop_1:
        return cw_47.gone(sq_left_drop_1, "sq_left_drop_1", false, "")
    if sq == sq_left_drop_2:
        return cw_48.gone(sq_left_drop_2, "sq_left_drop_2", false, "")
    if sq == sq_left_drop_3:
        return cw_49.gone(sq_left_drop_3, "sq_left_drop_3", false, "")
    if sq == sq_left_drop_4:
        return cw_50.gone(sq_left_drop_4, "sq_left_drop_4", false, "")
    if sq == sq_left_drop_5:
        return cw_51.gone(sq_left_drop_5, "sq_left_drop_5", false, "")
    if sq == sq_left_drop_6:
        return cw_52.gone(sq_left_drop_6, "sq_left_drop_6", false, "")
    if sq == sq_left_tower_1:
        return cw_53.gone(sq_left_tower_1, "sq_left_tower_1", false, "")
    if sq == sq_left_tower_2:
        return cw_54.gone(sq_left_tower_2, "sq_left_tower_2", false, "")
    if sq == sq_left_tower_3:
        return cw_55.gone(sq_left_tower_3, "sq_left_tower_3", false, "")
    if sq == sq_left_tower_4:
        return cw_56.gone(sq_left_tower_4, "sq_left_tower_4", false, "")
    if sq == sq_left_tower_5:
        return cw_57.gone(sq_left_tower_5, "sq_left_tower_5", false, "")
    if sq == sq_left_tower_6:
        return cw_58.gone(sq_left_tower_6, "sq_left_tower_6", false, "")
    if sq == sq_spidertank_1:
        return cw_59.gone(sq_spidertank_1, "sq_spidertank_1", false, "")
    if sq == sq_spidertank_2:
        return cw_60.gone(sq_spidertank_2, "sq_spidertank_2", false, "")
    if sq == sq_spidertank_shanks_1:
        return cw_61.gone(sq_spidertank_shanks_1, "sq_spidertank_shanks_1", false, "")
    if sq == sq_spidertank_shanks_2:
        return cw_62.gone(sq_spidertank_shanks_2, "sq_spidertank_shanks_2", false, "")
    if sq == sq_pike_1:
        return cw_63.gone(sq_pike_1, "sq_pike_1", true, "in the last fight of this world, before its end")
    if sq == sq_pike_2:
        return cw_64.gone(sq_pike_2, "sq_pike_2", true, "in the last fight of this world, before its end")
    if sq == sq_pike_3:
        return cw_65.gone(sq_pike_3, "sq_pike_3", true, "in the last fight of this world, before its end")
    if sq == sq_pike_4:
        return cw_66.gone(sq_pike_4, "sq_pike_4", true, "in the last fight of this world, before its end")
    if sq == sq_skiff_tank_dropper_1:
        return cw_67.gone(sq_skiff_tank_dropper_1, "sq_skiff_tank_dropper_1", true, "in the last fight of this world, before its end")
    if sq == sq_skiff_tank_dropper_2:
        return cw_68.gone(sq_skiff_tank_dropper_2, "sq_skiff_tank_dropper_2", true, "in the last fight of this world, before its end")
    if sq == sq_tower_exploders_1:
        return cw_69.gone(sq_tower_exploders_1, "sq_tower_exploders_1", true, "in the last fight of this world, before its end")
    if sq == sq_tower_exploders_2:
        return cw_70.gone(sq_tower_exploders_2, "sq_tower_exploders_2", true, "in the last fight of this world, before its end")
    if sq == sq_tower_fodder_1:
        return cw_71.gone(sq_tower_fodder_1, "sq_tower_fodder_1", true, "in the last fight of this world, before its end")
    if sq == sq_tower_fodder_2:
        return cw_72.gone(sq_tower_fodder_2, "sq_tower_fodder_2", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_scouts_1, "sq_scouts_1", false, "") or held
        held = cw_1.observe(sq_scouts_2, "sq_scouts_2", false, "") or held
        held = cw_2.observe(sq_scouts_3, "sq_scouts_3", false, "") or held
        held = cw_3.observe(sq_airplane_scouts_1, "sq_airplane_scouts_1", false, "") or held
        held = cw_4.observe(sq_airplane_scouts_2, "sq_airplane_scouts_2", false, "") or held
        held = cw_5.observe(sq_airplane_scouts_3, "sq_airplane_scouts_3", false, "") or held
        held = cw_6.observe(sq_depot_scouts_1, "sq_depot_scouts_1", false, "") or held
        held = cw_7.observe(sq_depot_scouts_2, "sq_depot_scouts_2", false, "") or held
        held = cw_8.observe(sq_depot_scouts_3, "sq_depot_scouts_3", false, "") or held
        held = cw_9.observe(sq_highway_snipers, "sq_highway_snipers", false, "") or held
        held = cw_10.observe(sq_pikes_right, "sq_pikes_right", false, "") or held
        held = cw_11.observe(sq_pikes_left, "sq_pikes_left", false, "") or held
        held = cw_12.observe(sq_bridge_guards, "sq_bridge_guards", false, "") or held
        held = cw_13.observe(sq_base_guards_1, "sq_base_guards_1", false, "") or held
        held = cw_14.observe(sq_base_guards_2, "sq_base_guards_2", false, "") or held
        held = cw_15.observe(sq_tower_ledge, "sq_tower_ledge", false, "") or held
        held = cw_16.observe(sq_tower_snipers, "sq_tower_snipers", false, "") or held
        held = cw_17.observe(sq_tower_front, "sq_tower_front", false, "") or held
        held = cw_19.observe(sq_right_drop_1, "sq_right_drop_1", false, "") or held
        held = cw_20.observe(sq_right_drop_2, "sq_right_drop_2", false, "") or held
        held = cw_21.observe(sq_right_drop_3, "sq_right_drop_3", false, "") or held
        held = cw_22.observe(sq_right_drop_4, "sq_right_drop_4", false, "") or held
        held = cw_23.observe(sq_right_drop_5, "sq_right_drop_5", false, "") or held
        held = cw_24.observe(sq_right_drop_6, "sq_right_drop_6", false, "") or held
        held = cw_25.observe(sq_right_depot_1, "sq_right_depot_1", false, "") or held
        held = cw_26.observe(sq_right_depot_2, "sq_right_depot_2", false, "") or held
        held = cw_27.observe(sq_right_depot_3, "sq_right_depot_3", false, "") or held
        held = cw_28.observe(sq_right_depot_4, "sq_right_depot_4", false, "") or held
        held = cw_29.observe(sq_right_depot_5, "sq_right_depot_5", false, "") or held
        held = cw_30.observe(sq_right_depot_6, "sq_right_depot_6", false, "") or held
        held = cw_32.observe(sq_center_drop_1, "sq_center_drop_1", false, "") or held
        held = cw_33.observe(sq_center_drop_2, "sq_center_drop_2", false, "") or held
        held = cw_34.observe(sq_center_drop_3, "sq_center_drop_3", false, "") or held
        held = cw_35.observe(sq_center_drop_4, "sq_center_drop_4", false, "") or held
        held = cw_36.observe(sq_center_drop_5, "sq_center_drop_5", false, "") or held
        held = cw_37.observe(sq_center_drop_6, "sq_center_drop_6", false, "") or held
        held = cw_38.observe(sq_center_tower_1, "sq_center_tower_1", false, "") or held
        held = cw_39.observe(sq_center_tower_2, "sq_center_tower_2", false, "") or held
        held = cw_40.observe(sq_center_tower_3, "sq_center_tower_3", false, "") or held
        held = cw_41.observe(sq_center_tower_4, "sq_center_tower_4", false, "") or held
        held = cw_42.observe(sq_center_tower_5, "sq_center_tower_5", false, "") or held
        held = cw_43.observe(sq_center_tower_6, "sq_center_tower_6", false, "") or held
        held = cw_44.observe(sq_tower_melee, "sq_tower_melee", false, "") or held
        held = cw_45.observe(sq_clearing_melee, "sq_clearing_melee", false, "") or held
        held = cw_47.observe(sq_left_drop_1, "sq_left_drop_1", false, "") or held
        held = cw_48.observe(sq_left_drop_2, "sq_left_drop_2", false, "") or held
        held = cw_49.observe(sq_left_drop_3, "sq_left_drop_3", false, "") or held
        held = cw_50.observe(sq_left_drop_4, "sq_left_drop_4", false, "") or held
        held = cw_51.observe(sq_left_drop_5, "sq_left_drop_5", false, "") or held
        held = cw_52.observe(sq_left_drop_6, "sq_left_drop_6", false, "") or held
        held = cw_53.observe(sq_left_tower_1, "sq_left_tower_1", false, "") or held
        held = cw_54.observe(sq_left_tower_2, "sq_left_tower_2", false, "") or held
        held = cw_55.observe(sq_left_tower_3, "sq_left_tower_3", false, "") or held
        held = cw_56.observe(sq_left_tower_4, "sq_left_tower_4", false, "") or held
        held = cw_57.observe(sq_left_tower_5, "sq_left_tower_5", false, "") or held
        held = cw_58.observe(sq_left_tower_6, "sq_left_tower_6", false, "") or held
        held = cw_59.observe(sq_spidertank_1, "sq_spidertank_1", false, "") or held
        held = cw_60.observe(sq_spidertank_2, "sq_spidertank_2", false, "") or held
        held = cw_61.observe(sq_spidertank_shanks_1, "sq_spidertank_shanks_1", false, "") or held
        held = cw_62.observe(sq_spidertank_shanks_2, "sq_spidertank_shanks_2", false, "") or held
        held = cw_63.observe(sq_pike_1, "sq_pike_1", true, "in the last fight of this world, before its end") or held
        held = cw_64.observe(sq_pike_2, "sq_pike_2", true, "in the last fight of this world, before its end") or held
        held = cw_65.observe(sq_pike_3, "sq_pike_3", true, "in the last fight of this world, before its end") or held
        held = cw_66.observe(sq_pike_4, "sq_pike_4", true, "in the last fight of this world, before its end") or held
        held = cw_67.observe(sq_skiff_tank_dropper_1, "sq_skiff_tank_dropper_1", true, "in the last fight of this world, before its end") or held
        held = cw_68.observe(sq_skiff_tank_dropper_2, "sq_skiff_tank_dropper_2", true, "in the last fight of this world, before its end") or held
        held = cw_69.observe(sq_tower_exploders_1, "sq_tower_exploders_1", true, "in the last fight of this world, before its end") or held
        held = cw_70.observe(sq_tower_exploders_2, "sq_tower_exploders_2", true, "in the last fight of this world, before its end") or held
        held = cw_71.observe(sq_tower_fodder_1, "sq_tower_fodder_1", true, "in the last fight of this world, before its end") or held
        held = cw_72.observe(sq_tower_fodder_2, "sq_tower_fodder_2", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_fireworks: no squad report from the game yet in this world: waits hold")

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

def raise_heavy():
    for o in o_heavy:
        o.create()

def raise_horn():
    o_gjallarhorn_prop.create()

def begin_approach():
    sc_approach.wake()

script sc_approach():
    place_squads([sq_scouts_1, sq_scouts_2, sq_scouts_3, sq_airplane_scouts_1, sq_airplane_scouts_2, sq_airplane_scouts_3, sq_depot_scouts_1, sq_depot_scouts_2, sq_depot_scouts_3], [])
    sleep_until(squads_dead([sq_scouts_1, sq_scouts_2, sq_scouts_3, sq_airplane_scouts_1, sq_airplane_scouts_2, sq_airplane_scouts_3, sq_depot_scouts_1, sq_depot_scouts_2, sq_depot_scouts_3], []))
    place_squads([sq_highway_snipers, sq_pikes_right, sq_pikes_left, sq_bridge_guards], [])
    sleep_until(squads_dead([sq_highway_snipers, sq_pikes_right, sq_pikes_left, sq_bridge_guards], []))
    place_squads([sq_base_guards_1, sq_base_guards_2, sq_tower_ledge, sq_tower_snipers, sq_tower_front], [])
    sleep_until(squads_dead([sq_base_guards_1, sq_base_guards_2, sq_tower_ledge, sq_tower_snipers, sq_tower_front], []))
    approach_done = true

def approach_cleared():
    return approach_done

def begin_defend():
    sc_defend.wake()

script sc_defend():
    place_squads([sq_skiff_defend_right, sq_right_drop_1, sq_right_drop_2, sq_right_drop_3, sq_right_drop_4, sq_right_drop_5, sq_right_drop_6, sq_right_depot_1, sq_right_depot_2, sq_right_depot_3, sq_right_depot_4, sq_right_depot_5, sq_right_depot_6], [])
    sleep_until(squads_dead([sq_skiff_defend_right, sq_right_drop_1, sq_right_drop_2, sq_right_drop_3, sq_right_drop_4, sq_right_drop_5, sq_right_drop_6, sq_right_depot_1, sq_right_depot_2, sq_right_depot_3, sq_right_depot_4, sq_right_depot_5, sq_right_depot_6], []))
    place_squads([sq_skiff_defend_center, sq_center_drop_1, sq_center_drop_2, sq_center_drop_3, sq_center_drop_4, sq_center_drop_5, sq_center_drop_6, sq_center_tower_1, sq_center_tower_2, sq_center_tower_3, sq_center_tower_4, sq_center_tower_5, sq_center_tower_6], [])
    sleep_until(squads_dead([sq_skiff_defend_center, sq_center_drop_1, sq_center_drop_2, sq_center_drop_3, sq_center_drop_4, sq_center_drop_5, sq_center_drop_6, sq_center_tower_1, sq_center_tower_2, sq_center_tower_3, sq_center_tower_4, sq_center_tower_5, sq_center_tower_6], []))
    place_squads([sq_tower_melee, sq_clearing_melee], [])
    sleep_until(squads_dead([sq_tower_melee, sq_clearing_melee], []))
    place_squads([sq_skiff_defend_left, sq_left_drop_1, sq_left_drop_2, sq_left_drop_3, sq_left_drop_4, sq_left_drop_5, sq_left_drop_6, sq_left_tower_1, sq_left_tower_2, sq_left_tower_3, sq_left_tower_4, sq_left_tower_5, sq_left_tower_6], [])
    sleep_until(squads_dead([sq_skiff_defend_left, sq_left_drop_1, sq_left_drop_2, sq_left_drop_3, sq_left_drop_4, sq_left_drop_5, sq_left_drop_6, sq_left_tower_1, sq_left_tower_2, sq_left_tower_3, sq_left_tower_4, sq_left_tower_5, sq_left_tower_6], []))
    defend_done = true

def defend_cleared():
    return defend_done

def begin_finale():
    sc_finale.wake()

script sc_finale():
    place_squads([sq_spidertank_1, sq_spidertank_2, sq_spidertank_shanks_1, sq_spidertank_shanks_2], [])
    sleep_until(squads_dead([sq_spidertank_1, sq_spidertank_2, sq_spidertank_shanks_1, sq_spidertank_shanks_2], []))
    place_squads([sq_pike_1, sq_pike_2, sq_pike_3, sq_pike_4, sq_skiff_tank_dropper_1, sq_skiff_tank_dropper_2], [])
    sleep_until(squads_dead([sq_pike_1, sq_pike_2, sq_pike_3, sq_pike_4, sq_skiff_tank_dropper_1, sq_skiff_tank_dropper_2], []))
    place_squads([sq_tower_exploders_1, sq_tower_exploders_2, sq_tower_fodder_1, sq_tower_fodder_2], [])
    sleep_until(squads_dead([sq_tower_exploders_1, sq_tower_exploders_2, sq_tower_fodder_1, sq_tower_fodder_2], []))
    finale_done = true

def finale_cleared():
    return finale_done
