# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\arena_champion_l34\arena_champion_l34\arena_champion_l34_sequences.es
#
# The sequences of Machine Wrath, in the bundle 0xabbe0f45 (no name found for it): the round,
# airlock, wave, faction, boss, twist, victory and treasure-room lines the phases start. Each has
# a start and a done call. The sequences carry their own durations (the rows hold them); the
# phases decide when each plays.

@activity_bundle(0xabbe0f45)
sequence music_cue
sequence seq_airlock
sequence seq_cabal
sequence seq_defend_twist
sequence seq_destroy_twist
sequence seq_fallen
sequence seq_round_1
sequence seq_round_2
sequence seq_round_3
sequence seq_round_4
sequence seq_round_end
sequence seq_round_final
sequence seq_salutation
sequence seq_servitor_boss
sequence seq_success
sequence seq_treasure_room
sequence seq_victory
sequence seq_vip_twist
sequence seq_wave_start_cabal
sequence seq_wave_start_fallen

# Where the rounds have got to (ours). A hard wipe resets the phase and rebuilds the scripts that wrote since it started; this script has no thread of
# its own and writes no row of its own (the phase's thread starts the sequences), so what it remembers survives the reset, and the phase
# starts again at the round it was in.
int at = 0

def round_at():
    return at

def enter(n):
    at = n

def start_music_cue():
    music_cue.start()

def done_music_cue():
    return music_cue.is_done()

def start_seq_airlock():
    seq_airlock.start()

def done_seq_airlock():
    return seq_airlock.is_done()

def start_seq_cabal():
    seq_cabal.start()

def done_seq_cabal():
    return seq_cabal.is_done()

def start_seq_defend_twist():
    seq_defend_twist.start()

def done_seq_defend_twist():
    return seq_defend_twist.is_done()

def start_seq_destroy_twist():
    seq_destroy_twist.start()

def done_seq_destroy_twist():
    return seq_destroy_twist.is_done()

def start_seq_fallen():
    seq_fallen.start()

def done_seq_fallen():
    return seq_fallen.is_done()

def start_seq_round_1():
    seq_round_1.start()

def done_seq_round_1():
    return seq_round_1.is_done()

def start_seq_round_2():
    seq_round_2.start()

def done_seq_round_2():
    return seq_round_2.is_done()

def start_seq_round_3():
    seq_round_3.start()

def done_seq_round_3():
    return seq_round_3.is_done()

def start_seq_round_4():
    seq_round_4.start()

def done_seq_round_4():
    return seq_round_4.is_done()

def start_seq_round_end():
    seq_round_end.start()

def done_seq_round_end():
    return seq_round_end.is_done()

def start_seq_round_final():
    seq_round_final.start()

def done_seq_round_final():
    return seq_round_final.is_done()

def start_seq_salutation():
    seq_salutation.start()

def done_seq_salutation():
    return seq_salutation.is_done()

def start_seq_servitor_boss():
    seq_servitor_boss.start()

def done_seq_servitor_boss():
    return seq_servitor_boss.is_done()

def start_seq_success():
    seq_success.start()

def done_seq_success():
    return seq_success.is_done()

def start_seq_treasure_room():
    seq_treasure_room.start()

def done_seq_treasure_room():
    return seq_treasure_room.is_done()

def start_seq_victory():
    seq_victory.start()

def done_seq_victory():
    return seq_victory.is_done()

def start_seq_vip_twist():
    seq_vip_twist.start()

def done_seq_vip_twist():
    return seq_vip_twist.is_done()

def start_seq_wave_start_cabal():
    seq_wave_start_cabal.start()

def done_seq_wave_start_cabal():
    return seq_wave_start_cabal.is_done()

def start_seq_wave_start_fallen():
    seq_wave_start_fallen.start()

def done_seq_wave_start_fallen():
    return seq_wave_start_fallen.is_done()
