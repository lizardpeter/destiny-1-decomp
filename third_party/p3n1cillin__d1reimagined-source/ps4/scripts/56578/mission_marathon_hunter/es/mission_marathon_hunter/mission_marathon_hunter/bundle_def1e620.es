# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_marathon_hunter\mission_marathon_hunter\bundle_def1e620.es
#
# The push to Tevis: the bundle 0xdef1e620 (slice set 0; no name found for it). Written: the 19
# squads (sq_push_*), Tevis's interaction (pf_placement_tevis_interact, an object with an
# interactable), the objects o_tavis_cinematic, o_tavis_interact and o_hunter_bow_orb and the nine
# spawn triggers and the guards trigger with their volumes. The order of the squads, the groups
# and which squad waits for which trigger (the one of its own name) are ours (inferred from the
# names). Not written: the disable triggers and volumes, the three enemy objectives (obj_push_*),
# the squad group, the firing areas and influencer sets, the kill volume and the globals: nothing
# says what places them.

@activity_bundle(0xdef1e620)
bool push_done = false
trigger_volume tv_push_snipers01_spawn
player_trigger pt_push_snipers01_spawn bind(tv_push_snipers01_spawn)
trigger_volume tv_push_mid01_spawn
player_trigger pt_push_mid01_spawn bind(tv_push_mid01_spawn)
trigger_volume tv_push_ledge04_spawn
player_trigger pt_push_ledge04_spawn bind(tv_push_ledge04_spawn)
trigger_volume tv_push_ledge05_spawn
player_trigger pt_push_ledge05_spawn bind(tv_push_ledge05_spawn)
trigger_volume tv_push_gate_b_front01_spawn
player_trigger pt_push_gate_b_front01_spawn bind(tv_push_gate_b_front01_spawn)
trigger_volume tv_push_gate_b_back01_spawn
player_trigger pt_push_gate_b_back01_spawn bind(tv_push_gate_b_back01_spawn)
trigger_volume tv_push_back01_spawn
player_trigger pt_push_back01_spawn bind(tv_push_back01_spawn)
trigger_volume tv_push_back02_spawn
player_trigger pt_push_back02_spawn bind(tv_push_back02_spawn)
trigger_volume tv_push_back04_spawn
player_trigger pt_push_back04_spawn bind(tv_push_back04_spawn)
trigger_volume tv_tevis_guards01
player_trigger pt_tevis_guards01 bind(tv_tevis_guards01)
object o_tavis_cinematic
object o_tavis_interact
object o_hunter_bow_orb
squad sq_push_gate_a01
squad sq_push_ledge01
squad sq_push_ledge02
squad sq_push_ledge03
squad sq_push_snipers01
squad sq_push_snipers_cloud01
squad sq_push_mid01
squad sq_push_mid_cloud01
squad sq_push_ledge04
squad sq_push_ledge05
squad sq_push_gate_b_front01
squad sq_push_gate_b_back01
squad sq_push_back01
squad sq_push_back02
squad sq_push_back03
squad sq_push_back04
squad sq_push_back05
squad sq_push_tevis01
squad sq_push_tevis02
mission_marathon_hunter_interact pf_placement_tevis_interact
mission_marathon_hunter_squadwait cw_0
mission_marathon_hunter_squadwait cw_1
mission_marathon_hunter_squadwait cw_2
mission_marathon_hunter_squadwait cw_3
mission_marathon_hunter_squadwait cw_4
mission_marathon_hunter_squadwait cw_5
mission_marathon_hunter_squadwait cw_6
mission_marathon_hunter_squadwait cw_7
mission_marathon_hunter_squadwait cw_8
mission_marathon_hunter_squadwait cw_9
mission_marathon_hunter_squadwait cw_10
mission_marathon_hunter_squadwait cw_11
mission_marathon_hunter_squadwait cw_12
mission_marathon_hunter_squadwait cw_13
mission_marathon_hunter_squadwait cw_14
mission_marathon_hunter_squadwait cw_15
mission_marathon_hunter_squadwait cw_16
mission_marathon_hunter_squadwait cw_17
mission_marathon_hunter_squadwait cw_18

def arm_squad(sq):
    pass

# The wait on a squad (ours, see mission_marathon_hunter_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_push_gate_a01:
        cw_0.mark()
    if sq == sq_push_ledge01:
        cw_1.mark()
    if sq == sq_push_ledge02:
        cw_2.mark()
    if sq == sq_push_ledge03:
        cw_3.mark()
    if sq == sq_push_snipers01:
        cw_4.mark()
    if sq == sq_push_snipers_cloud01:
        cw_5.mark()
    if sq == sq_push_mid01:
        cw_6.mark()
    if sq == sq_push_mid_cloud01:
        cw_7.mark()
    if sq == sq_push_ledge04:
        cw_8.mark()
    if sq == sq_push_ledge05:
        cw_9.mark()
    if sq == sq_push_gate_b_front01:
        cw_10.mark()
    if sq == sq_push_gate_b_back01:
        cw_11.mark()
    if sq == sq_push_back01:
        cw_12.mark()
    if sq == sq_push_back02:
        cw_13.mark()
    if sq == sq_push_back03:
        cw_14.mark()
    if sq == sq_push_back04:
        cw_15.mark()
    if sq == sq_push_back05:
        cw_16.mark()
    if sq == sq_push_tevis01:
        cw_17.mark()
    if sq == sq_push_tevis02:
        cw_18.mark()
    pass

def squad_gone(sq):
    if sq == sq_push_gate_a01:
        return cw_0.gone(sq_push_gate_a01, "sq_push_gate_a01", false, "")
    if sq == sq_push_ledge01:
        return cw_1.gone(sq_push_ledge01, "sq_push_ledge01", false, "")
    if sq == sq_push_ledge02:
        return cw_2.gone(sq_push_ledge02, "sq_push_ledge02", false, "")
    if sq == sq_push_ledge03:
        return cw_3.gone(sq_push_ledge03, "sq_push_ledge03", false, "")
    if sq == sq_push_snipers01:
        return cw_4.gone(sq_push_snipers01, "sq_push_snipers01", false, "")
    if sq == sq_push_snipers_cloud01:
        return cw_5.skip("sq_push_snipers_cloud01")
    if sq == sq_push_mid01:
        return cw_6.gone(sq_push_mid01, "sq_push_mid01", false, "")
    if sq == sq_push_mid_cloud01:
        return cw_7.skip("sq_push_mid_cloud01")
    if sq == sq_push_ledge04:
        return cw_8.gone(sq_push_ledge04, "sq_push_ledge04", false, "")
    if sq == sq_push_ledge05:
        return cw_9.gone(sq_push_ledge05, "sq_push_ledge05", false, "")
    if sq == sq_push_gate_b_front01:
        return cw_10.gone(sq_push_gate_b_front01, "sq_push_gate_b_front01", false, "")
    if sq == sq_push_gate_b_back01:
        return cw_11.gone(sq_push_gate_b_back01, "sq_push_gate_b_back01", false, "")
    if sq == sq_push_back01:
        return cw_12.gone(sq_push_back01, "sq_push_back01", false, "")
    if sq == sq_push_back02:
        return cw_13.gone(sq_push_back02, "sq_push_back02", false, "")
    if sq == sq_push_back03:
        return cw_14.gone(sq_push_back03, "sq_push_back03", false, "")
    if sq == sq_push_back04:
        return cw_15.gone(sq_push_back04, "sq_push_back04", false, "")
    if sq == sq_push_back05:
        return cw_16.gone(sq_push_back05, "sq_push_back05", false, "")
    if sq == sq_push_tevis01:
        return cw_17.gone(sq_push_tevis01, "sq_push_tevis01", false, "")
    if sq == sq_push_tevis02:
        return cw_18.gone(sq_push_tevis02, "sq_push_tevis02", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_push_gate_a01, "sq_push_gate_a01", false, "") or held
        held = cw_1.observe(sq_push_ledge01, "sq_push_ledge01", false, "") or held
        held = cw_2.observe(sq_push_ledge02, "sq_push_ledge02", false, "") or held
        held = cw_3.observe(sq_push_ledge03, "sq_push_ledge03", false, "") or held
        held = cw_4.observe(sq_push_snipers01, "sq_push_snipers01", false, "") or held
        held = cw_6.observe(sq_push_mid01, "sq_push_mid01", false, "") or held
        held = cw_8.observe(sq_push_ledge04, "sq_push_ledge04", false, "") or held
        held = cw_9.observe(sq_push_ledge05, "sq_push_ledge05", false, "") or held
        held = cw_10.observe(sq_push_gate_b_front01, "sq_push_gate_b_front01", false, "") or held
        held = cw_11.observe(sq_push_gate_b_back01, "sq_push_gate_b_back01", false, "") or held
        held = cw_12.observe(sq_push_back01, "sq_push_back01", false, "") or held
        held = cw_13.observe(sq_push_back02, "sq_push_back02", false, "") or held
        held = cw_14.observe(sq_push_back03, "sq_push_back03", false, "") or held
        held = cw_15.observe(sq_push_back04, "sq_push_back04", false, "") or held
        held = cw_16.observe(sq_push_back05, "sq_push_back05", false, "") or held
        held = cw_17.observe(sq_push_tevis01, "sq_push_tevis01", false, "") or held
        held = cw_18.observe(sq_push_tevis02, "sq_push_tevis02", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("mission_marathon_hunter: no squad report from the game yet in this world: waits hold")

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

def begin_push():
    sc_push.wake()

script sc_push():
    place_squads([sq_push_gate_a01, sq_push_ledge01, sq_push_ledge02, sq_push_ledge03], [])
    sleep_until(squads_dead([sq_push_gate_a01, sq_push_ledge01, sq_push_ledge02, sq_push_ledge03], []))
    pt_push_snipers01_spawn.reset()
    sleep_until(pt_push_snipers01_spawn.is_triggered())
    place_squads([sq_push_snipers01, sq_push_snipers_cloud01], [])
    sleep_until(squads_dead([sq_push_snipers01, sq_push_snipers_cloud01], []))
    pt_push_mid01_spawn.reset()
    sleep_until(pt_push_mid01_spawn.is_triggered())
    place_squads([sq_push_mid01, sq_push_mid_cloud01], [])
    sleep_until(squads_dead([sq_push_mid01, sq_push_mid_cloud01], []))
    pt_push_ledge04_spawn.reset()
    sleep_until(pt_push_ledge04_spawn.is_triggered())
    place_squads([sq_push_ledge04], [])
    sleep_until(squads_dead([sq_push_ledge04], []))
    pt_push_ledge05_spawn.reset()
    sleep_until(pt_push_ledge05_spawn.is_triggered())
    place_squads([sq_push_ledge05], [])
    sleep_until(squads_dead([sq_push_ledge05], []))
    pt_push_gate_b_front01_spawn.reset()
    sleep_until(pt_push_gate_b_front01_spawn.is_triggered())
    place_squads([sq_push_gate_b_front01], [])
    sleep_until(squads_dead([sq_push_gate_b_front01], []))
    pt_push_gate_b_back01_spawn.reset()
    sleep_until(pt_push_gate_b_back01_spawn.is_triggered())
    place_squads([sq_push_gate_b_back01], [])
    sleep_until(squads_dead([sq_push_gate_b_back01], []))
    pt_push_back01_spawn.reset()
    sleep_until(pt_push_back01_spawn.is_triggered())
    place_squads([sq_push_back01], [])
    sleep_until(squads_dead([sq_push_back01], []))
    pt_push_back02_spawn.reset()
    sleep_until(pt_push_back02_spawn.is_triggered())
    place_squads([sq_push_back02, sq_push_back03], [])
    sleep_until(squads_dead([sq_push_back02, sq_push_back03], []))
    pt_push_back04_spawn.reset()
    sleep_until(pt_push_back04_spawn.is_triggered())
    place_squads([sq_push_back04, sq_push_back05], [])
    sleep_until(squads_dead([sq_push_back04, sq_push_back05], []))
    pt_tevis_guards01.reset()
    sleep_until(pt_tevis_guards01.is_triggered())
    place_squads([sq_push_tevis01, sq_push_tevis02], [])
    sleep_until(squads_dead([sq_push_tevis01, sq_push_tevis02], []))
    push_done = true

def push_cleared():
    return push_done

def arm_tevis():
    o_tavis_interact.create()
    pf_placement_tevis_interact.arm()

def tevis_used():
    return pf_placement_tevis_interact.used()

def tevis_disarm():
    pf_placement_tevis_interact.disarm()

def raise_bow():
    o_tavis_cinematic.create()
    o_hunter_bow_orb.create()
