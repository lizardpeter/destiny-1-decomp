# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\moon_raid_1\moon_raid_1\moon_raid_1_audio.es
#
# The raid's cues: a bundle of its own (0x446cbbee, the FNV-1 of this name) with five
# sequences and nothing to fight. cue1 and cue3 have six parts and cue2 has one; a cue
# plays the part its switch names (set_switch_mask, one bit a part, the first is
# "start"). Two parts of cue1 are bound to the volumes of the fall and of the landing,
# and so is falling: they are for who is in them. That gives cue1 to the Hellmouth and
# the Abyss, and leaves cue2 the bridge and cue3 the two bosses. The masks and the moments
# of all three are those one run of the original sends. cue3 is one piece over both bosses:
# Ir Yut's end does not stop it, and Crota's fight goes on with it. After a wipe in Crota's
# room the cues are at rest, and the next try starts cue3 anew, with parts of its own (a
# phase reset would bring back what played when the phase started, so wiped() rests them).
# cue2 is not stopped by the bridge's end: that wipe or the raid's end ends it.
#
# of_sword is not used: nothing in the rows says who it names.

@activity_bundle("moon_raid_1_audio")
sequence cue1
sequence cue2
sequence cue3
sequence ascent
sequence falling
bool cue3_playing = false   # the council's cue3 is still on
int cue3_parts = 27         # Crota's fight: 27 on the council's cue3, 16 on one started anew
bool crota_begun = false    # Crota has been fought

# The party stands before the pit.
def arrive():
    cue1.set_switch_mask(1)
    cue1.start()

def bridge_grows():
    cue1.set_switch_mask(2)

# The way down is open: the fall and the landing have parts of their own.
def fall():
    cue1.set_switch_mask(7)
    falling.start()

def abyss():
    cue1.set_switch_mask(15)
    cue1.start()

# Somebody stands on the last plate.
def abyss_finale():
    cue1.set_switch_mask(31)

# The Abyss' last bridge stands.
def abyss_bridge_built():
    cue1.set_switch_mask(63)

def abyss_done():
    cue1.stop()

def bridge():
    cue1.stop()
    cue2.set_switch_mask(1)
    cue2.start()

def council():
    cue3.set_switch_mask(1)
    cue3.start()
    cue3_playing = true

# The fight with Ir Yut begins.
def song():
    cue3.set_switch_mask(3)

# Her song is over, or she is dead (the run does not tell which).
def song_ends():
    cue3.set_switch_mask(11)

# Crota's phase begins again.
def wiped():
    if crota_begun:
        cue2.stop()
        cue3.stop()

def crota():
    crota_begun = true
    if cue3_playing:
        cue3_parts = 27
        cue3.set_switch_mask(cue3_parts)
    else:
        cue3_parts = 16
        cue3.set_switch_mask(cue3_parts)
        cue3.start()
    cue3_playing = false

# The Swordbearer is dead and his sword is out; and the sword is gone.
def sword_out():
    cue3.set_switch_mask(cue3_parts + 32)

def sword_gone():
    cue3.set_switch_mask(cue3_parts)

def crota_dead():
    cue3.stop()
    ascent.start()

def crota_done():
    cue2.stop()
    cue3.stop()
