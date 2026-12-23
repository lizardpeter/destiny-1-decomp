# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_nitrogen\quest_nitrogen\bundle_1e92ac86.es
#
# The lower garden: the bundle 0x1e92ac86 (slice set 104; no name found for it). Written: the 25
# praetorian, 25 vip and 25 goblin squads, the five reinforce spawner squads and the final boss,
# and the door o_door_uppergarden_taken (opened as the phase starts: a stand-in, ours). The five
# waves and their order are ours (inferred from the names). Not written: the squads' member rows,
# the monitor pm_lowergarden, the teleport point, the lowergarden location, the AI objective and
# the squad groups (the rows list no children), the firing areas and influencer sets.

@activity_bundle(0x1e92ac86)
bool garden_done = false
static_array<squad, 25> sq_praetorians
static_array<squad, 25> sq_vip
squad sq_goblin0
squad sq_goblin1
squad sq_goblin2
squad sq_goblin3
squad sq_goblin4
squad reinforce_spawners01
squad sq_goblin5
squad sq_goblin6
squad sq_goblin7
squad sq_goblin8
squad sq_goblin9
squad reinforce_spawners02
squad sq_goblin10
squad sq_goblin11
squad sq_goblin12
squad sq_goblin13
squad sq_goblin14
squad reinforce_spawners03
squad sq_goblin15
squad sq_goblin16
squad sq_goblin17
squad sq_goblin18
squad sq_goblin19
squad reinforce_spawners04
squad sq_goblin20
squad sq_goblin21
squad sq_goblin22
squad sq_goblin23
squad sq_goblin24
squad reinforce_spawners05
squad sq_final_boss
objective ai_objective_nitrogen
object o_door_uppergarden_taken
quest_nitrogen_squadwait cw_0
quest_nitrogen_squadwait cw_1
quest_nitrogen_squadwait cw_2
quest_nitrogen_squadwait cw_3
quest_nitrogen_squadwait cw_4
quest_nitrogen_squadwait cw_5
quest_nitrogen_squadwait cw_6
quest_nitrogen_squadwait cw_7
quest_nitrogen_squadwait cw_8
quest_nitrogen_squadwait cw_9
quest_nitrogen_squadwait cw_10
quest_nitrogen_squadwait cw_11
quest_nitrogen_squadwait cw_12
quest_nitrogen_squadwait cw_13
quest_nitrogen_squadwait cw_14
quest_nitrogen_squadwait cw_15
quest_nitrogen_squadwait cw_16
quest_nitrogen_squadwait cw_17
quest_nitrogen_squadwait cw_18
quest_nitrogen_squadwait cw_19
quest_nitrogen_squadwait cw_20
quest_nitrogen_squadwait cw_21
quest_nitrogen_squadwait cw_22
quest_nitrogen_squadwait cw_23
quest_nitrogen_squadwait cw_24
quest_nitrogen_squadwait cw_25
quest_nitrogen_squadwait cw_26
quest_nitrogen_squadwait cw_27
quest_nitrogen_squadwait cw_28
quest_nitrogen_squadwait cw_29
quest_nitrogen_squadwait cw_30
quest_nitrogen_squadwait cw_31
quest_nitrogen_squadwait cw_32
quest_nitrogen_squadwait cw_33
quest_nitrogen_squadwait cw_34
quest_nitrogen_squadwait cw_35
quest_nitrogen_squadwait cw_36
quest_nitrogen_squadwait cw_37
quest_nitrogen_squadwait cw_38
quest_nitrogen_squadwait cw_39
quest_nitrogen_squadwait cw_40
quest_nitrogen_squadwait cw_41
quest_nitrogen_squadwait cw_42
quest_nitrogen_squadwait cw_43
quest_nitrogen_squadwait cw_44
quest_nitrogen_squadwait cw_45
quest_nitrogen_squadwait cw_46
quest_nitrogen_squadwait cw_47
quest_nitrogen_squadwait cw_48
quest_nitrogen_squadwait cw_49
quest_nitrogen_squadwait cw_50
quest_nitrogen_squadwait cw_51
quest_nitrogen_squadwait cw_52
quest_nitrogen_squadwait cw_53
quest_nitrogen_squadwait cw_54
quest_nitrogen_squadwait cw_55
quest_nitrogen_squadwait cw_56
quest_nitrogen_squadwait cw_57
quest_nitrogen_squadwait cw_58
quest_nitrogen_squadwait cw_59
quest_nitrogen_squadwait cw_60
quest_nitrogen_squadwait cw_61
quest_nitrogen_squadwait cw_62
quest_nitrogen_squadwait cw_63
quest_nitrogen_squadwait cw_64
quest_nitrogen_squadwait cw_65
quest_nitrogen_squadwait cw_66
quest_nitrogen_squadwait cw_67
quest_nitrogen_squadwait cw_68
quest_nitrogen_squadwait cw_69
quest_nitrogen_squadwait cw_70
quest_nitrogen_squadwait cw_71
quest_nitrogen_squadwait cw_72
quest_nitrogen_squadwait cw_73
quest_nitrogen_squadwait cw_74
quest_nitrogen_squadwait cw_75

def arm_squad(sq):
    sq.set_objective(ai_objective_nitrogen)

# The wait on a squad (ours, see quest_nitrogen_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_praetorians[0]:
        cw_0.mark()
    if sq == sq_praetorians[1]:
        cw_1.mark()
    if sq == sq_praetorians[2]:
        cw_2.mark()
    if sq == sq_praetorians[3]:
        cw_3.mark()
    if sq == sq_praetorians[4]:
        cw_4.mark()
    if sq == sq_vip[0]:
        cw_5.mark()
    if sq == sq_vip[1]:
        cw_6.mark()
    if sq == sq_vip[2]:
        cw_7.mark()
    if sq == sq_vip[3]:
        cw_8.mark()
    if sq == sq_vip[4]:
        cw_9.mark()
    if sq == sq_goblin0:
        cw_10.mark()
    if sq == sq_goblin1:
        cw_11.mark()
    if sq == sq_goblin2:
        cw_12.mark()
    if sq == sq_goblin3:
        cw_13.mark()
    if sq == sq_goblin4:
        cw_14.mark()
    if sq == sq_praetorians[5]:
        cw_15.mark()
    if sq == sq_praetorians[6]:
        cw_16.mark()
    if sq == sq_praetorians[7]:
        cw_17.mark()
    if sq == sq_praetorians[8]:
        cw_18.mark()
    if sq == sq_praetorians[9]:
        cw_19.mark()
    if sq == sq_vip[5]:
        cw_20.mark()
    if sq == sq_vip[6]:
        cw_21.mark()
    if sq == sq_vip[7]:
        cw_22.mark()
    if sq == sq_vip[8]:
        cw_23.mark()
    if sq == sq_vip[9]:
        cw_24.mark()
    if sq == sq_goblin5:
        cw_25.mark()
    if sq == sq_goblin6:
        cw_26.mark()
    if sq == sq_goblin7:
        cw_27.mark()
    if sq == sq_goblin8:
        cw_28.mark()
    if sq == sq_goblin9:
        cw_29.mark()
    if sq == sq_praetorians[10]:
        cw_30.mark()
    if sq == sq_praetorians[11]:
        cw_31.mark()
    if sq == sq_praetorians[12]:
        cw_32.mark()
    if sq == sq_praetorians[13]:
        cw_33.mark()
    if sq == sq_praetorians[14]:
        cw_34.mark()
    if sq == sq_vip[10]:
        cw_35.mark()
    if sq == sq_vip[11]:
        cw_36.mark()
    if sq == sq_vip[12]:
        cw_37.mark()
    if sq == sq_vip[13]:
        cw_38.mark()
    if sq == sq_vip[14]:
        cw_39.mark()
    if sq == sq_goblin10:
        cw_40.mark()
    if sq == sq_goblin11:
        cw_41.mark()
    if sq == sq_goblin12:
        cw_42.mark()
    if sq == sq_goblin13:
        cw_43.mark()
    if sq == sq_goblin14:
        cw_44.mark()
    if sq == sq_praetorians[15]:
        cw_45.mark()
    if sq == sq_praetorians[16]:
        cw_46.mark()
    if sq == sq_praetorians[17]:
        cw_47.mark()
    if sq == sq_praetorians[18]:
        cw_48.mark()
    if sq == sq_praetorians[19]:
        cw_49.mark()
    if sq == sq_vip[15]:
        cw_50.mark()
    if sq == sq_vip[16]:
        cw_51.mark()
    if sq == sq_vip[17]:
        cw_52.mark()
    if sq == sq_vip[18]:
        cw_53.mark()
    if sq == sq_vip[19]:
        cw_54.mark()
    if sq == sq_goblin15:
        cw_55.mark()
    if sq == sq_goblin16:
        cw_56.mark()
    if sq == sq_goblin17:
        cw_57.mark()
    if sq == sq_goblin18:
        cw_58.mark()
    if sq == sq_goblin19:
        cw_59.mark()
    if sq == sq_praetorians[20]:
        cw_60.mark()
    if sq == sq_praetorians[21]:
        cw_61.mark()
    if sq == sq_praetorians[22]:
        cw_62.mark()
    if sq == sq_praetorians[23]:
        cw_63.mark()
    if sq == sq_praetorians[24]:
        cw_64.mark()
    if sq == sq_vip[20]:
        cw_65.mark()
    if sq == sq_vip[21]:
        cw_66.mark()
    if sq == sq_vip[22]:
        cw_67.mark()
    if sq == sq_vip[23]:
        cw_68.mark()
    if sq == sq_vip[24]:
        cw_69.mark()
    if sq == sq_goblin20:
        cw_70.mark()
    if sq == sq_goblin21:
        cw_71.mark()
    if sq == sq_goblin22:
        cw_72.mark()
    if sq == sq_goblin23:
        cw_73.mark()
    if sq == sq_goblin24:
        cw_74.mark()
    if sq == sq_final_boss:
        cw_75.mark()
    pass

def squad_gone(sq):
    if sq == sq_praetorians[0]:
        return cw_0.gone(sq_praetorians[0], "sq_praetorians[0]", false, "")
    if sq == sq_praetorians[1]:
        return cw_1.gone(sq_praetorians[1], "sq_praetorians[1]", false, "")
    if sq == sq_praetorians[2]:
        return cw_2.gone(sq_praetorians[2], "sq_praetorians[2]", false, "")
    if sq == sq_praetorians[3]:
        return cw_3.gone(sq_praetorians[3], "sq_praetorians[3]", false, "")
    if sq == sq_praetorians[4]:
        return cw_4.gone(sq_praetorians[4], "sq_praetorians[4]", false, "")
    if sq == sq_vip[0]:
        return cw_5.gone(sq_vip[0], "sq_vip[0]", false, "")
    if sq == sq_vip[1]:
        return cw_6.gone(sq_vip[1], "sq_vip[1]", false, "")
    if sq == sq_vip[2]:
        return cw_7.gone(sq_vip[2], "sq_vip[2]", false, "")
    if sq == sq_vip[3]:
        return cw_8.gone(sq_vip[3], "sq_vip[3]", false, "")
    if sq == sq_vip[4]:
        return cw_9.gone(sq_vip[4], "sq_vip[4]", false, "")
    if sq == sq_goblin0:
        return cw_10.gone(sq_goblin0, "sq_goblin0", false, "")
    if sq == sq_goblin1:
        return cw_11.gone(sq_goblin1, "sq_goblin1", false, "")
    if sq == sq_goblin2:
        return cw_12.gone(sq_goblin2, "sq_goblin2", false, "")
    if sq == sq_goblin3:
        return cw_13.gone(sq_goblin3, "sq_goblin3", false, "")
    if sq == sq_goblin4:
        return cw_14.gone(sq_goblin4, "sq_goblin4", false, "")
    if sq == sq_praetorians[5]:
        return cw_15.gone(sq_praetorians[5], "sq_praetorians[5]", false, "")
    if sq == sq_praetorians[6]:
        return cw_16.gone(sq_praetorians[6], "sq_praetorians[6]", false, "")
    if sq == sq_praetorians[7]:
        return cw_17.gone(sq_praetorians[7], "sq_praetorians[7]", false, "")
    if sq == sq_praetorians[8]:
        return cw_18.gone(sq_praetorians[8], "sq_praetorians[8]", false, "")
    if sq == sq_praetorians[9]:
        return cw_19.gone(sq_praetorians[9], "sq_praetorians[9]", false, "")
    if sq == sq_vip[5]:
        return cw_20.gone(sq_vip[5], "sq_vip[5]", false, "")
    if sq == sq_vip[6]:
        return cw_21.gone(sq_vip[6], "sq_vip[6]", false, "")
    if sq == sq_vip[7]:
        return cw_22.gone(sq_vip[7], "sq_vip[7]", false, "")
    if sq == sq_vip[8]:
        return cw_23.gone(sq_vip[8], "sq_vip[8]", false, "")
    if sq == sq_vip[9]:
        return cw_24.gone(sq_vip[9], "sq_vip[9]", false, "")
    if sq == sq_goblin5:
        return cw_25.gone(sq_goblin5, "sq_goblin5", false, "")
    if sq == sq_goblin6:
        return cw_26.gone(sq_goblin6, "sq_goblin6", false, "")
    if sq == sq_goblin7:
        return cw_27.gone(sq_goblin7, "sq_goblin7", false, "")
    if sq == sq_goblin8:
        return cw_28.gone(sq_goblin8, "sq_goblin8", false, "")
    if sq == sq_goblin9:
        return cw_29.gone(sq_goblin9, "sq_goblin9", false, "")
    if sq == sq_praetorians[10]:
        return cw_30.gone(sq_praetorians[10], "sq_praetorians[10]", false, "")
    if sq == sq_praetorians[11]:
        return cw_31.gone(sq_praetorians[11], "sq_praetorians[11]", false, "")
    if sq == sq_praetorians[12]:
        return cw_32.gone(sq_praetorians[12], "sq_praetorians[12]", false, "")
    if sq == sq_praetorians[13]:
        return cw_33.gone(sq_praetorians[13], "sq_praetorians[13]", false, "")
    if sq == sq_praetorians[14]:
        return cw_34.gone(sq_praetorians[14], "sq_praetorians[14]", false, "")
    if sq == sq_vip[10]:
        return cw_35.gone(sq_vip[10], "sq_vip[10]", false, "")
    if sq == sq_vip[11]:
        return cw_36.gone(sq_vip[11], "sq_vip[11]", false, "")
    if sq == sq_vip[12]:
        return cw_37.gone(sq_vip[12], "sq_vip[12]", false, "")
    if sq == sq_vip[13]:
        return cw_38.gone(sq_vip[13], "sq_vip[13]", false, "")
    if sq == sq_vip[14]:
        return cw_39.gone(sq_vip[14], "sq_vip[14]", false, "")
    if sq == sq_goblin10:
        return cw_40.gone(sq_goblin10, "sq_goblin10", false, "")
    if sq == sq_goblin11:
        return cw_41.gone(sq_goblin11, "sq_goblin11", false, "")
    if sq == sq_goblin12:
        return cw_42.gone(sq_goblin12, "sq_goblin12", false, "")
    if sq == sq_goblin13:
        return cw_43.gone(sq_goblin13, "sq_goblin13", false, "")
    if sq == sq_goblin14:
        return cw_44.gone(sq_goblin14, "sq_goblin14", false, "")
    if sq == sq_praetorians[15]:
        return cw_45.gone(sq_praetorians[15], "sq_praetorians[15]", false, "")
    if sq == sq_praetorians[16]:
        return cw_46.gone(sq_praetorians[16], "sq_praetorians[16]", false, "")
    if sq == sq_praetorians[17]:
        return cw_47.gone(sq_praetorians[17], "sq_praetorians[17]", false, "")
    if sq == sq_praetorians[18]:
        return cw_48.gone(sq_praetorians[18], "sq_praetorians[18]", false, "")
    if sq == sq_praetorians[19]:
        return cw_49.gone(sq_praetorians[19], "sq_praetorians[19]", false, "")
    if sq == sq_vip[15]:
        return cw_50.gone(sq_vip[15], "sq_vip[15]", false, "")
    if sq == sq_vip[16]:
        return cw_51.gone(sq_vip[16], "sq_vip[16]", false, "")
    if sq == sq_vip[17]:
        return cw_52.gone(sq_vip[17], "sq_vip[17]", false, "")
    if sq == sq_vip[18]:
        return cw_53.gone(sq_vip[18], "sq_vip[18]", false, "")
    if sq == sq_vip[19]:
        return cw_54.gone(sq_vip[19], "sq_vip[19]", false, "")
    if sq == sq_goblin15:
        return cw_55.gone(sq_goblin15, "sq_goblin15", false, "")
    if sq == sq_goblin16:
        return cw_56.gone(sq_goblin16, "sq_goblin16", false, "")
    if sq == sq_goblin17:
        return cw_57.gone(sq_goblin17, "sq_goblin17", false, "")
    if sq == sq_goblin18:
        return cw_58.gone(sq_goblin18, "sq_goblin18", false, "")
    if sq == sq_goblin19:
        return cw_59.gone(sq_goblin19, "sq_goblin19", false, "")
    if sq == sq_praetorians[20]:
        return cw_60.gone(sq_praetorians[20], "sq_praetorians[20]", true, "in the last fight of this world, before its end")
    if sq == sq_praetorians[21]:
        return cw_61.gone(sq_praetorians[21], "sq_praetorians[21]", true, "in the last fight of this world, before its end")
    if sq == sq_praetorians[22]:
        return cw_62.gone(sq_praetorians[22], "sq_praetorians[22]", true, "in the last fight of this world, before its end")
    if sq == sq_praetorians[23]:
        return cw_63.gone(sq_praetorians[23], "sq_praetorians[23]", true, "in the last fight of this world, before its end")
    if sq == sq_praetorians[24]:
        return cw_64.gone(sq_praetorians[24], "sq_praetorians[24]", true, "in the last fight of this world, before its end")
    if sq == sq_vip[20]:
        return cw_65.gone(sq_vip[20], "sq_vip[20]", true, "in the last fight of this world, before its end")
    if sq == sq_vip[21]:
        return cw_66.gone(sq_vip[21], "sq_vip[21]", true, "in the last fight of this world, before its end")
    if sq == sq_vip[22]:
        return cw_67.gone(sq_vip[22], "sq_vip[22]", true, "in the last fight of this world, before its end")
    if sq == sq_vip[23]:
        return cw_68.gone(sq_vip[23], "sq_vip[23]", true, "in the last fight of this world, before its end")
    if sq == sq_vip[24]:
        return cw_69.gone(sq_vip[24], "sq_vip[24]", true, "in the last fight of this world, before its end")
    if sq == sq_goblin20:
        return cw_70.gone(sq_goblin20, "sq_goblin20", true, "in the last fight of this world, before its end")
    if sq == sq_goblin21:
        return cw_71.gone(sq_goblin21, "sq_goblin21", true, "in the last fight of this world, before its end")
    if sq == sq_goblin22:
        return cw_72.gone(sq_goblin22, "sq_goblin22", true, "in the last fight of this world, before its end")
    if sq == sq_goblin23:
        return cw_73.gone(sq_goblin23, "sq_goblin23", true, "in the last fight of this world, before its end")
    if sq == sq_goblin24:
        return cw_74.gone(sq_goblin24, "sq_goblin24", true, "in the last fight of this world, before its end")
    if sq == sq_final_boss:
        return cw_75.gone(sq_final_boss, "sq_final_boss", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_praetorians[0], "sq_praetorians[0]", false, "") or held
        held = cw_1.observe(sq_praetorians[1], "sq_praetorians[1]", false, "") or held
        held = cw_2.observe(sq_praetorians[2], "sq_praetorians[2]", false, "") or held
        held = cw_3.observe(sq_praetorians[3], "sq_praetorians[3]", false, "") or held
        held = cw_4.observe(sq_praetorians[4], "sq_praetorians[4]", false, "") or held
        held = cw_5.observe(sq_vip[0], "sq_vip[0]", false, "") or held
        held = cw_6.observe(sq_vip[1], "sq_vip[1]", false, "") or held
        held = cw_7.observe(sq_vip[2], "sq_vip[2]", false, "") or held
        held = cw_8.observe(sq_vip[3], "sq_vip[3]", false, "") or held
        held = cw_9.observe(sq_vip[4], "sq_vip[4]", false, "") or held
        held = cw_10.observe(sq_goblin0, "sq_goblin0", false, "") or held
        held = cw_11.observe(sq_goblin1, "sq_goblin1", false, "") or held
        held = cw_12.observe(sq_goblin2, "sq_goblin2", false, "") or held
        held = cw_13.observe(sq_goblin3, "sq_goblin3", false, "") or held
        held = cw_14.observe(sq_goblin4, "sq_goblin4", false, "") or held
        held = cw_15.observe(sq_praetorians[5], "sq_praetorians[5]", false, "") or held
        held = cw_16.observe(sq_praetorians[6], "sq_praetorians[6]", false, "") or held
        held = cw_17.observe(sq_praetorians[7], "sq_praetorians[7]", false, "") or held
        held = cw_18.observe(sq_praetorians[8], "sq_praetorians[8]", false, "") or held
        held = cw_19.observe(sq_praetorians[9], "sq_praetorians[9]", false, "") or held
        held = cw_20.observe(sq_vip[5], "sq_vip[5]", false, "") or held
        held = cw_21.observe(sq_vip[6], "sq_vip[6]", false, "") or held
        held = cw_22.observe(sq_vip[7], "sq_vip[7]", false, "") or held
        held = cw_23.observe(sq_vip[8], "sq_vip[8]", false, "") or held
        held = cw_24.observe(sq_vip[9], "sq_vip[9]", false, "") or held
        held = cw_25.observe(sq_goblin5, "sq_goblin5", false, "") or held
        held = cw_26.observe(sq_goblin6, "sq_goblin6", false, "") or held
        held = cw_27.observe(sq_goblin7, "sq_goblin7", false, "") or held
        held = cw_28.observe(sq_goblin8, "sq_goblin8", false, "") or held
        held = cw_29.observe(sq_goblin9, "sq_goblin9", false, "") or held
        held = cw_30.observe(sq_praetorians[10], "sq_praetorians[10]", false, "") or held
        held = cw_31.observe(sq_praetorians[11], "sq_praetorians[11]", false, "") or held
        held = cw_32.observe(sq_praetorians[12], "sq_praetorians[12]", false, "") or held
        held = cw_33.observe(sq_praetorians[13], "sq_praetorians[13]", false, "") or held
        held = cw_34.observe(sq_praetorians[14], "sq_praetorians[14]", false, "") or held
        held = cw_35.observe(sq_vip[10], "sq_vip[10]", false, "") or held
        held = cw_36.observe(sq_vip[11], "sq_vip[11]", false, "") or held
        held = cw_37.observe(sq_vip[12], "sq_vip[12]", false, "") or held
        held = cw_38.observe(sq_vip[13], "sq_vip[13]", false, "") or held
        held = cw_39.observe(sq_vip[14], "sq_vip[14]", false, "") or held
        held = cw_40.observe(sq_goblin10, "sq_goblin10", false, "") or held
        held = cw_41.observe(sq_goblin11, "sq_goblin11", false, "") or held
        held = cw_42.observe(sq_goblin12, "sq_goblin12", false, "") or held
        held = cw_43.observe(sq_goblin13, "sq_goblin13", false, "") or held
        held = cw_44.observe(sq_goblin14, "sq_goblin14", false, "") or held
        held = cw_45.observe(sq_praetorians[15], "sq_praetorians[15]", false, "") or held
        held = cw_46.observe(sq_praetorians[16], "sq_praetorians[16]", false, "") or held
        held = cw_47.observe(sq_praetorians[17], "sq_praetorians[17]", false, "") or held
        held = cw_48.observe(sq_praetorians[18], "sq_praetorians[18]", false, "") or held
        held = cw_49.observe(sq_praetorians[19], "sq_praetorians[19]", false, "") or held
        held = cw_50.observe(sq_vip[15], "sq_vip[15]", false, "") or held
        held = cw_51.observe(sq_vip[16], "sq_vip[16]", false, "") or held
        held = cw_52.observe(sq_vip[17], "sq_vip[17]", false, "") or held
        held = cw_53.observe(sq_vip[18], "sq_vip[18]", false, "") or held
        held = cw_54.observe(sq_vip[19], "sq_vip[19]", false, "") or held
        held = cw_55.observe(sq_goblin15, "sq_goblin15", false, "") or held
        held = cw_56.observe(sq_goblin16, "sq_goblin16", false, "") or held
        held = cw_57.observe(sq_goblin17, "sq_goblin17", false, "") or held
        held = cw_58.observe(sq_goblin18, "sq_goblin18", false, "") or held
        held = cw_59.observe(sq_goblin19, "sq_goblin19", false, "") or held
        held = cw_60.observe(sq_praetorians[20], "sq_praetorians[20]", true, "in the last fight of this world, before its end") or held
        held = cw_61.observe(sq_praetorians[21], "sq_praetorians[21]", true, "in the last fight of this world, before its end") or held
        held = cw_62.observe(sq_praetorians[22], "sq_praetorians[22]", true, "in the last fight of this world, before its end") or held
        held = cw_63.observe(sq_praetorians[23], "sq_praetorians[23]", true, "in the last fight of this world, before its end") or held
        held = cw_64.observe(sq_praetorians[24], "sq_praetorians[24]", true, "in the last fight of this world, before its end") or held
        held = cw_65.observe(sq_vip[20], "sq_vip[20]", true, "in the last fight of this world, before its end") or held
        held = cw_66.observe(sq_vip[21], "sq_vip[21]", true, "in the last fight of this world, before its end") or held
        held = cw_67.observe(sq_vip[22], "sq_vip[22]", true, "in the last fight of this world, before its end") or held
        held = cw_68.observe(sq_vip[23], "sq_vip[23]", true, "in the last fight of this world, before its end") or held
        held = cw_69.observe(sq_vip[24], "sq_vip[24]", true, "in the last fight of this world, before its end") or held
        held = cw_70.observe(sq_goblin20, "sq_goblin20", true, "in the last fight of this world, before its end") or held
        held = cw_71.observe(sq_goblin21, "sq_goblin21", true, "in the last fight of this world, before its end") or held
        held = cw_72.observe(sq_goblin22, "sq_goblin22", true, "in the last fight of this world, before its end") or held
        held = cw_73.observe(sq_goblin23, "sq_goblin23", true, "in the last fight of this world, before its end") or held
        held = cw_74.observe(sq_goblin24, "sq_goblin24", true, "in the last fight of this world, before its end") or held
        held = cw_75.observe(sq_final_boss, "sq_final_boss", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_nitrogen: no squad report from the game yet in this world: waits hold")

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

# stand-in (ours): opened when the area's objective starts; the trigger is not in the rows
def open_doors():
    o_door_uppergarden_taken.create()
    o_door_uppergarden_taken.set_device_position(1)

def begin_garden():
    sc_garden.wake()

script sc_garden():
    place_squads([sq_praetorians[0], sq_praetorians[1], sq_praetorians[2], sq_praetorians[3], sq_praetorians[4], sq_vip[0], sq_vip[1], sq_vip[2], sq_vip[3], sq_vip[4], sq_goblin0, sq_goblin1, sq_goblin2, sq_goblin3, sq_goblin4, reinforce_spawners01], [])
    sleep_until(squads_dead([sq_praetorians[0], sq_praetorians[1], sq_praetorians[2], sq_praetorians[3], sq_praetorians[4], sq_vip[0], sq_vip[1], sq_vip[2], sq_vip[3], sq_vip[4], sq_goblin0, sq_goblin1, sq_goblin2, sq_goblin3, sq_goblin4, reinforce_spawners01], []))
    place_squads([sq_praetorians[5], sq_praetorians[6], sq_praetorians[7], sq_praetorians[8], sq_praetorians[9], sq_vip[5], sq_vip[6], sq_vip[7], sq_vip[8], sq_vip[9], sq_goblin5, sq_goblin6, sq_goblin7, sq_goblin8, sq_goblin9, reinforce_spawners02], [])
    sleep_until(squads_dead([sq_praetorians[5], sq_praetorians[6], sq_praetorians[7], sq_praetorians[8], sq_praetorians[9], sq_vip[5], sq_vip[6], sq_vip[7], sq_vip[8], sq_vip[9], sq_goblin5, sq_goblin6, sq_goblin7, sq_goblin8, sq_goblin9, reinforce_spawners02], []))
    place_squads([sq_praetorians[10], sq_praetorians[11], sq_praetorians[12], sq_praetorians[13], sq_praetorians[14], sq_vip[10], sq_vip[11], sq_vip[12], sq_vip[13], sq_vip[14], sq_goblin10, sq_goblin11, sq_goblin12, sq_goblin13, sq_goblin14, reinforce_spawners03], [])
    sleep_until(squads_dead([sq_praetorians[10], sq_praetorians[11], sq_praetorians[12], sq_praetorians[13], sq_praetorians[14], sq_vip[10], sq_vip[11], sq_vip[12], sq_vip[13], sq_vip[14], sq_goblin10, sq_goblin11, sq_goblin12, sq_goblin13, sq_goblin14, reinforce_spawners03], []))
    place_squads([sq_praetorians[15], sq_praetorians[16], sq_praetorians[17], sq_praetorians[18], sq_praetorians[19], sq_vip[15], sq_vip[16], sq_vip[17], sq_vip[18], sq_vip[19], sq_goblin15, sq_goblin16, sq_goblin17, sq_goblin18, sq_goblin19, reinforce_spawners04], [])
    sleep_until(squads_dead([sq_praetorians[15], sq_praetorians[16], sq_praetorians[17], sq_praetorians[18], sq_praetorians[19], sq_vip[15], sq_vip[16], sq_vip[17], sq_vip[18], sq_vip[19], sq_goblin15, sq_goblin16, sq_goblin17, sq_goblin18, sq_goblin19, reinforce_spawners04], []))
    place_squads([sq_praetorians[20], sq_praetorians[21], sq_praetorians[22], sq_praetorians[23], sq_praetorians[24], sq_vip[20], sq_vip[21], sq_vip[22], sq_vip[23], sq_vip[24], sq_goblin20, sq_goblin21, sq_goblin22, sq_goblin23, sq_goblin24, reinforce_spawners05], [])
    sleep_until(squads_dead([sq_praetorians[20], sq_praetorians[21], sq_praetorians[22], sq_praetorians[23], sq_praetorians[24], sq_vip[20], sq_vip[21], sq_vip[22], sq_vip[23], sq_vip[24], sq_goblin20, sq_goblin21, sq_goblin22, sq_goblin23, sq_goblin24, reinforce_spawners05], []))
    place_squads([sq_final_boss], [])
    sleep_until(squads_dead([sq_final_boss], []))
    garden_done = true

def garden_cleared():
    return garden_done
