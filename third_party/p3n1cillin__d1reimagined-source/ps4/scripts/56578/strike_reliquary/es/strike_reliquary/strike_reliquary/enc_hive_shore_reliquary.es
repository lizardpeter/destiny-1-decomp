# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_reliquary\strike_reliquary\enc_hive_shore_reliquary.es
#
# The Hive shore: the encounter of warsat_hiveshore and goto_hiveshore, in the bundle whose
# group id is 0x3e36929d (slice set 120, region hive_shore; its name was not found, so the file
# name is ours and the bundle is written as its hash). The war satellite's three waves (the
# squads named sq_warsat_wave1 to 3 with their anchors, two cutters and a skiff), and the pod
# door (o_pod_door, with the volume pt_door_entry) the party opens to leave. The bundle holds a
# Taken and a Fallen variant of each wave (sq_taken_warsat_*, sq_fallen_warsat_*) and a private
# countdown prefab: only the unprefixed squads are placed, which of the three the strike plays
# is open. Authored from the row names; the order inside a wave is ours. Not written: the
# countdown prefab (its sequences, its monitor and its cover objects), the blight prefabs, the
# Taken mines, the ammo crates and the fx object.

@activity_bundle(0x3E36929D)
bool warsat_done = false
object o_pod_door
squad sq_warsat_wave1
squad sq_warsat_wave1_anchor
squad sq_warsat_wave1_1
squad sq_warsat_wave1_anchor_1
squad sq_warsat_wave1_2
squad sq_warsat_wave1_anchor_2
squad sq_warsat_wave2
squad sq_warsat_wave2_anchor
squad sq_warsat_wave2_1
squad sq_warsat_wave2_anchor_1
squad sq_warsat_wave2_2
squad sq_warsat_wave2_anchor_2
squad sq_warsat_wave3
squad sq_warsat_wave3_anchor
squad sq_warsat_wave3_1
squad sq_warsat_wave3_anchor_1
squad sq_warsat_wave3_anchor_1_named
squad sq_warsat_wave3_2
squad sq_warsat_wave3_anchor_2
squad sq_warsat_cutter
squad sq_warsat_cutter_1
squad sq_warsat_skiff
trigger_volume tv_door_entry
player_trigger pt_door_entry bind(tv_door_entry)
interactable _pod_use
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

# The wait on a squad (ours, see strike_reliquary_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_warsat_wave1:
        cw_0.mark()
    if sq == sq_warsat_wave1_anchor:
        cw_1.mark()
    if sq == sq_warsat_wave1_1:
        cw_2.mark()
    if sq == sq_warsat_wave1_anchor_1:
        cw_3.mark()
    if sq == sq_warsat_wave1_2:
        cw_4.mark()
    if sq == sq_warsat_wave1_anchor_2:
        cw_5.mark()
    if sq == sq_warsat_wave2:
        cw_6.mark()
    if sq == sq_warsat_wave2_anchor:
        cw_7.mark()
    if sq == sq_warsat_wave2_1:
        cw_8.mark()
    if sq == sq_warsat_wave2_anchor_1:
        cw_9.mark()
    if sq == sq_warsat_wave2_2:
        cw_10.mark()
    if sq == sq_warsat_wave2_anchor_2:
        cw_11.mark()
    if sq == sq_warsat_cutter:
        cw_12.mark()
    if sq == sq_warsat_cutter_1:
        cw_13.mark()
    if sq == sq_warsat_wave3:
        cw_14.mark()
    if sq == sq_warsat_wave3_anchor:
        cw_15.mark()
    if sq == sq_warsat_wave3_1:
        cw_16.mark()
    if sq == sq_warsat_wave3_anchor_1:
        cw_17.mark()
    if sq == sq_warsat_wave3_anchor_1_named:
        cw_18.mark()
    if sq == sq_warsat_wave3_2:
        cw_19.mark()
    if sq == sq_warsat_wave3_anchor_2:
        cw_20.mark()
    if sq == sq_warsat_skiff:
        cw_21.mark()
    pass

def squad_gone(sq):
    if sq == sq_warsat_wave1:
        return cw_0.gone(sq_warsat_wave1, "sq_warsat_wave1", false, "")
    if sq == sq_warsat_wave1_anchor:
        return cw_1.gone(sq_warsat_wave1_anchor, "sq_warsat_wave1_anchor", false, "")
    if sq == sq_warsat_wave1_1:
        return cw_2.gone(sq_warsat_wave1_1, "sq_warsat_wave1_1", false, "")
    if sq == sq_warsat_wave1_anchor_1:
        return cw_3.gone(sq_warsat_wave1_anchor_1, "sq_warsat_wave1_anchor_1", false, "")
    if sq == sq_warsat_wave1_2:
        return cw_4.gone(sq_warsat_wave1_2, "sq_warsat_wave1_2", false, "")
    if sq == sq_warsat_wave1_anchor_2:
        return cw_5.gone(sq_warsat_wave1_anchor_2, "sq_warsat_wave1_anchor_2", false, "")
    if sq == sq_warsat_wave2:
        return cw_6.gone(sq_warsat_wave2, "sq_warsat_wave2", false, "")
    if sq == sq_warsat_wave2_anchor:
        return cw_7.gone(sq_warsat_wave2_anchor, "sq_warsat_wave2_anchor", false, "")
    if sq == sq_warsat_wave2_1:
        return cw_8.gone(sq_warsat_wave2_1, "sq_warsat_wave2_1", false, "")
    if sq == sq_warsat_wave2_anchor_1:
        return cw_9.gone(sq_warsat_wave2_anchor_1, "sq_warsat_wave2_anchor_1", false, "")
    if sq == sq_warsat_wave2_2:
        return cw_10.gone(sq_warsat_wave2_2, "sq_warsat_wave2_2", false, "")
    if sq == sq_warsat_wave2_anchor_2:
        return cw_11.gone(sq_warsat_wave2_anchor_2, "sq_warsat_wave2_anchor_2", false, "")
    if sq == sq_warsat_cutter:
        return cw_12.gone(sq_warsat_cutter, "sq_warsat_cutter", false, "")
    if sq == sq_warsat_cutter_1:
        return cw_13.gone(sq_warsat_cutter_1, "sq_warsat_cutter_1", false, "")
    if sq == sq_warsat_wave3:
        return cw_14.gone(sq_warsat_wave3, "sq_warsat_wave3", false, "")
    if sq == sq_warsat_wave3_anchor:
        return cw_15.gone(sq_warsat_wave3_anchor, "sq_warsat_wave3_anchor", false, "")
    if sq == sq_warsat_wave3_1:
        return cw_16.gone(sq_warsat_wave3_1, "sq_warsat_wave3_1", false, "")
    if sq == sq_warsat_wave3_anchor_1:
        return cw_17.gone(sq_warsat_wave3_anchor_1, "sq_warsat_wave3_anchor_1", false, "")
    if sq == sq_warsat_wave3_anchor_1_named:
        return cw_18.gone(sq_warsat_wave3_anchor_1_named, "sq_warsat_wave3_anchor_1_named", false, "")
    if sq == sq_warsat_wave3_2:
        return cw_19.gone(sq_warsat_wave3_2, "sq_warsat_wave3_2", false, "")
    if sq == sq_warsat_wave3_anchor_2:
        return cw_20.gone(sq_warsat_wave3_anchor_2, "sq_warsat_wave3_anchor_2", false, "")
    if sq == sq_warsat_skiff:
        return cw_21.skip("sq_warsat_skiff")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_warsat_wave1, "sq_warsat_wave1", false, "") or held
        held = cw_1.observe(sq_warsat_wave1_anchor, "sq_warsat_wave1_anchor", false, "") or held
        held = cw_2.observe(sq_warsat_wave1_1, "sq_warsat_wave1_1", false, "") or held
        held = cw_3.observe(sq_warsat_wave1_anchor_1, "sq_warsat_wave1_anchor_1", false, "") or held
        held = cw_4.observe(sq_warsat_wave1_2, "sq_warsat_wave1_2", false, "") or held
        held = cw_5.observe(sq_warsat_wave1_anchor_2, "sq_warsat_wave1_anchor_2", false, "") or held
        held = cw_6.observe(sq_warsat_wave2, "sq_warsat_wave2", false, "") or held
        held = cw_7.observe(sq_warsat_wave2_anchor, "sq_warsat_wave2_anchor", false, "") or held
        held = cw_8.observe(sq_warsat_wave2_1, "sq_warsat_wave2_1", false, "") or held
        held = cw_9.observe(sq_warsat_wave2_anchor_1, "sq_warsat_wave2_anchor_1", false, "") or held
        held = cw_10.observe(sq_warsat_wave2_2, "sq_warsat_wave2_2", false, "") or held
        held = cw_11.observe(sq_warsat_wave2_anchor_2, "sq_warsat_wave2_anchor_2", false, "") or held
        held = cw_12.observe(sq_warsat_cutter, "sq_warsat_cutter", false, "") or held
        held = cw_13.observe(sq_warsat_cutter_1, "sq_warsat_cutter_1", false, "") or held
        held = cw_14.observe(sq_warsat_wave3, "sq_warsat_wave3", false, "") or held
        held = cw_15.observe(sq_warsat_wave3_anchor, "sq_warsat_wave3_anchor", false, "") or held
        held = cw_16.observe(sq_warsat_wave3_1, "sq_warsat_wave3_1", false, "") or held
        held = cw_17.observe(sq_warsat_wave3_anchor_1, "sq_warsat_wave3_anchor_1", false, "") or held
        held = cw_18.observe(sq_warsat_wave3_anchor_1_named, "sq_warsat_wave3_anchor_1_named", false, "") or held
        held = cw_19.observe(sq_warsat_wave3_2, "sq_warsat_wave3_2", false, "") or held
        held = cw_20.observe(sq_warsat_wave3_anchor_2, "sq_warsat_wave3_anchor_2", false, "") or held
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

def user_import():
    _pod_use.import_only_bind(o_pod_door)

def begin_warsat():
    sc_warsat.wake()

script sc_warsat():
    fight([sq_warsat_wave1, sq_warsat_wave1_anchor, sq_warsat_wave1_1, sq_warsat_wave1_anchor_1, sq_warsat_wave1_2, sq_warsat_wave1_anchor_2])
    fight([sq_warsat_wave2, sq_warsat_wave2_anchor, sq_warsat_wave2_1, sq_warsat_wave2_anchor_1, sq_warsat_wave2_2, sq_warsat_wave2_anchor_2, sq_warsat_cutter, sq_warsat_cutter_1])
    fight([sq_warsat_wave3, sq_warsat_wave3_anchor, sq_warsat_wave3_1, sq_warsat_wave3_anchor_1, sq_warsat_wave3_anchor_1_named, sq_warsat_wave3_2, sq_warsat_wave3_anchor_2, sq_warsat_skiff])
    warsat_done = true

def warsat_cleared():
    return warsat_done

# The wait on the door's volume is a blocking def, not a polled one: the shared pass (arm.mjs) arms a trigger only in front
# of a sleep_until it can see, and a trigger nobody armed never fires, so the door was never placed. Ours.
def wait_door():
    pt_door_entry.reset()
    sleep_until(pt_door_entry.is_triggered())

def arm_door():
    o_pod_door.create()
    _pod_use.enable_all_players()

def door_used():
    return _pod_use.is_active()
