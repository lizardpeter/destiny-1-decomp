# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m0_5_hangar\act_cosmo_m0_5_hangar\bundle_0de80b0d.es
#
# Dialogue and music rows from the 56578 export. All delays and cue masks here follow the 56578
# Fukugen Daihon reference.

@activity_bundle(0x0de80b0d)
sequence seq_m_intro
sequence seq_m_cue1
sequence seq_m_ascent
sequence seq_d_o1_s01
sequence seq_d_o1_s02
sequence seq_d_o2_s02
sequence seq_d_o2_s04
sequence seq_d_o2_s05
sequence seq_d_o2_s06
sequence seq_d_o4_s01
sequence seq_d_o4_s02
sequence seq_d_o4_s03
sequence seq_d_o4_s05

def place_group(squads):
    for sq in squads:
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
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

def start_intro():
    seq_m_intro.start()

def queue_opening_line():
    sc_opening_line.wake()

script sc_opening_line():
    sleep(1.3)
    seq_d_o1_s01.start()

def after_first_scan():
    seq_d_o1_s02.start()
    sleep(27.4)
    seq_d_o2_s02.start()
    seq_d_o2_s04.start()

def after_second_scan():
    seq_d_o2_s04.stop()
    seq_d_o2_s05.start()
    sleep(7.8)
    seq_d_o2_s06.start()
    sleep(2.9)

def start_hangar():
    seq_m_cue1.start()
    seq_m_cue1.set_switch_mask(3)
    seq_d_o4_s01.start()
    seq_d_o4_s02.start()

def hangar_entered():
    seq_m_cue1.set_switch_mask(7)

def announce_reinforcements():
    sleep(2.1)
    seq_m_cue1.set_switch_mask(15)
    seq_d_o4_s03.start()
    sleep(2.9)

def stop_hangar_music():
    seq_m_cue1.stop()

def before_results():
    seq_d_o4_s01.stop()
    seq_d_o4_s02.stop()
    sleep(2.1)

def play_outro():
    seq_m_ascent.start()
    sleep(1.6)
    seq_d_o4_s05.start()
