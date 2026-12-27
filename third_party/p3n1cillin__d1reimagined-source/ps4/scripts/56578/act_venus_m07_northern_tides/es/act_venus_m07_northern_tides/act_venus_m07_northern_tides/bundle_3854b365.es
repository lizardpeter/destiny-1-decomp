# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m07_northern_tides\act_venus_m07_northern_tides\bundle_3854b365.es
#
# The music and Ghost lines of the phases, as helpers the phases call, with their gaps. The bundle
# name is ours.

@activity_bundle(0x3854b365)
sequence venus_m07_music_cue2
sequence venus_m07_music_ascent
sequence md_vn07_010_25
sequence md_vn07_010_30
sequence md_vn07_010_50
sequence md_vn07_020_10
sequence md_vn07_020_80
sequence md_vn07_020_100
sequence md_vn07_020_120
sequence md_vn07_020_130
sequence md_vn07_010_10  # recorded sequences
sequence md_vn07_010_40  # recorded sequences
sequence md_vn07_020_30  # recorded sequences
sequence md_vn07_020_50  # recorded sequences
sequence venus_m07_intro_music  # recorded sequences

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

# The Ghost's lines and the music steps the phases ask for.
def scan_talk(on):
    if on:
        md_vn07_010_25.start()
        md_vn07_010_30.start()
    else:
        md_vn07_010_25.stop()
        md_vn07_010_30.stop()

def scan_afterword():
    md_vn07_010_50.start()
    sleep(5)

def goto_talk(on):
    if on:
        md_vn07_020_10.start()
    else:
        md_vn07_020_10.stop()

def ascent_music():
    venus_m07_music_cue2.start()
    venus_m07_music_cue2.set_switch_mask(1)

def top_of_steps_line():
    md_vn07_020_100.start()

def summon_line():
    md_vn07_020_80.start()

def music_step(n):
    venus_m07_music_cue2.set_switch_mask(n)

# the fade-out after the Gatelord: quiet first, then the two last lines over the ascent music
def curtain():
    sleep(6)
    venus_m07_music_cue2.stop()
    sleep(1)
    md_vn07_020_120.start()
    sleep(4)
    md_vn07_020_130.start()
    venus_m07_music_ascent.start()
