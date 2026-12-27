# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m2_dome_c\act_cosmo_m2_dome_c\bundle_82945a01.es
#
# The Ghost's lines at the amplifiers: rows of the sequence bundle 0x82945a01 (no name found for
# it). Which lines go with which moment is read from the recording's cues (a change of the
# objective's count, its end) and the order in the 56578 reference notes; ours. The bundle's other
# lines are cued by tools/strike-gen/sequences.mjs.

@activity_bundle(0x82945a01)
sequence seq_d_o1_s02
sequence seq_d_o1_s032a
sequence seq_d_o1_s032b
sequence seq_d_o1_s036a
sequence seq_d_o1_s036b
sequence seq_d_o1_s04a
sequence seq_d_o1_s04b
sequence seq_d_o1_s05
sequence seq_d_o1_s01  # recorded sequences
sequence seq_d_o1_s011  # recorded sequences
sequence seq_d_o1_s014  # recorded sequences
sequence seq_d_o1_s017  # recorded sequences
sequence seq_d_o2_s005  # recorded sequences
sequence seq_d_o2_s01  # recorded sequences
sequence seq_d_o2_s03  # recorded sequences
sequence seq_d_o2_s034  # recorded sequences
sequence seq_d_o2_s04  # recorded sequences
sequence seq_m_intro  # recorded sequences
sequence seq_cosmo2_rasputin  # recorded sequences
sequence seq_d_o1_s016  # recorded sequences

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

def shore_reached():
    sc_shore.wake()

script sc_shore():
    sleep(1.9)  # one run of the live capture: 1.9 s after the first cage appears
    seq_d_o1_s02.cue_start()

def first_scanned():
    seq_d_o1_s032a.cue_start()
    seq_d_o1_s032b.cue_start()
    seq_d_o1_s036a.cue_start()
    seq_d_o1_s036b.cue_start()

def second_scanned():
    seq_d_o1_s04a.cue_start()
    seq_d_o1_s04b.cue_start()

def shore_done():
    sc_after.wake()

script sc_after():
    sleep(4)  # one run of the live capture: 4 s after the objective is done
    seq_d_o1_s05.cue_start()
