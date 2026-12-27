# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m5_strength\act_moon_m5_strength\bundle_f385d0ca.es
#
# The Ghost's lines and the music: the bundle 0xf385d0ca (no name found for it; 37 rows, 24 of
# them sequences). Written: the Hellmouth lines in order (each waits for the one before to end,
# then pauses the time one capture-timed run shows), the launch tubes lines (started together,
# stopped when the cinematic trigger is reached), the cinematic's after-line and the intro music.
# The strength music and the ending's lines are driven from the chamber bundle and the last phase
# (they name these sequence rows). Not written: seq_d_o1_s03, s05, s06, s07, s09, seq_d_o2_s02,
# s04, s052 and the nine volumes beside them (nothing says when they start). The lines are heard
# only if the client plays the sequence rows the host sends; the stop and switch-mask calls do not
# reach the client yet (the activity host drops them).

@activity_bundle(0xf385d0ca)
bool hellmouth_done = false
bool launch_stop = false
bool scanned_one = false
bool scanned_both = false
sequence seq_d_o1_s02
sequence seq_d_o1_s04
sequence seq_d_o1_s01
sequence seq_d_o1_s075
sequence seq_d_o1_s078
sequence seq_d_o1_s08
sequence seq_music_intro
sequence seq_d_o2_s03
sequence seq_strength_music
sequence seq_d_o2_s05
sequence seq_d_o2_s06
sequence seq_d_o2_s07
sequence seq_music_ascent
sequence seq_d_o2_s01
sequence seq_d_o2_s012
sequence seq_d_o2_s014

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

def hellmouth_lines_done():
    return hellmouth_done

def first_scanned():
    scanned_one = true

def second_scanned():
    scanned_one = true
    scanned_both = true

def cine_trigger_reached():
    launch_stop = true

def after_cinematic():
    seq_d_o2_s03.start()

def chamber_line_stop():
    seq_d_o2_s03.stop()

# The chamber's music and the ending's lines. They are rows of this bundle: the chamber and the last phase call these.
def strength_music_start():
    seq_strength_music.start()

def strength_music_mask(mask):
    seq_strength_music.set_switch_mask(mask)

def strength_music_stop():
    seq_strength_music.stop()

def strength_line():
    seq_d_o2_s05.start()

def ending_line():
    seq_d_o2_s06.start()

def ending_line_done():
    return seq_d_o2_s06.is_done()

def shard_line():
    seq_d_o2_s07.start()

def shard_line_done():
    return seq_d_o2_s07.is_done()

def ascent_music():
    seq_music_ascent.start()

# The Ghost's lines and the intro music, from the moment the party is ready. Each line waits for the one before to end (is_done) and then
# pauses the time one capture run shows between the two; those pauses are open values. The two lines about the scans wait for the scan.
@startup()
script sc_audio_main():
    sleep_until(c_player_script_utilities.all_players_are_ready())
    seq_music_intro.start()
    seq_d_o1_s02.start()
    sleep_until(seq_d_o1_s02.is_done())
    sleep(0.8)  # open value: from one capture run
    seq_d_o1_s04.start()
    sleep_until(seq_d_o1_s04.is_done())
    sleep(1.8)  # open value: from one capture run
    seq_d_o1_s01.start()
    sleep_until(scanned_one)
    sleep(2.3)  # open value: from one capture run
    seq_d_o1_s075.start()
    sleep_until(scanned_both)
    sleep(2.3)  # open value: from one capture run
    seq_d_o1_s078.start()
    sleep_until(seq_d_o1_s078.is_done())
    sleep(3.4)  # open value: from one capture run
    seq_d_o1_s08.start()
    sleep_until(seq_d_o1_s08.is_done())
    hellmouth_done = true
    seq_d_o2_s01.start()
    seq_d_o2_s012.start()
    seq_d_o2_s014.start()
    sleep_until(launch_stop)
    seq_d_o2_s01.stop()
    seq_d_o2_s012.stop()
    seq_d_o2_s014.stop()
