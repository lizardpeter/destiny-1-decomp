# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m01_engineering\act_venus_m01_engineering\bundle_529d4bdc.es
#
# The Ghost lines and the music, with their triggers, as helpers the phases call. The bundle name
# is ours.

@activity_bundle(0x529d4bdc)
sequence md_vn01_020_50
sequence md_vn01_020_60
sequence md_vn01_020_70
sequence md_vn01_020_100
sequence md_vn01_010_60
sequence md_vn01_010_70
sequence md_vn01_010_80
sequence md_vn01_010_90
sequence venus_m01_music_cue1
sequence venus_m01_music_ascent
trigger_volume tv_vn01_010_70
player_trigger pt_vn01_010_70 bind(tv_vn01_010_70)
trigger_volume tv_venus_m01_cue1_start
player_trigger pt_venus_m01_cue1_start bind(tv_venus_m01_cue1_start)
sequence md_vn01_010_15  # recorded sequences
sequence venus_m01_intro_music  # recorded sequences

def arm_squad(sq):
    pass

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

def arrays_dead(groups):
    for group in groups:
        for sq in group:
            if sq.alive_count() > 0:
                return false
    return true

def squads_dead(squads, groups):
    return group_dead(squads) and arrays_dead(groups)

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

# A Ghost line is started, and later waited for.
def line_starts(s):
    s.start()

def line_ends(s):
    sleep_until(s.is_done())

def music_step(n):
    venus_m01_music_cue1.set_switch_mask(n)

def entrance_music_off():
    venus_m01_music_cue1.stop()

def ascent_music_on():
    venus_m01_music_ascent.start()
