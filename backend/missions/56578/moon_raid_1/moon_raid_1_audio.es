# Crota's End, its music: a bundle of its own, five sequences. Ours. The raid's packages have no spoken line: these five and the
# Hive's cry before a wave (au_hive_wave_announce, au_wave_announce) are all that its bundles can play.
#
# cue1 is for the Hellmouth and the Abyss, cue2 the Bridge, cue3 both bosses. Which part a cue plays its switch says, a bit
# for each part. The moments and the masks are those of one run of the original, as D1 Reimagined read them from a capture
# (their file of this name, 2026-12-27); what each part is, nothing says.
@activity_bundle("moon_raid_1_audio")
sequence cue1
sequence cue2
sequence cue3
sequence ascent
sequence falling
bool bosses_cue = false
int crota_mask = 27

def arrive():
    cue1.set_switch_mask(1)
    cue1.start()

# The pit's bridge stands: the fall comes next.
def fall():
    cue1.set_switch_mask(7)
    falling.start()

def abyss():
    cue1.set_switch_mask(15)
    cue1.start()

def abyss_plate():
    cue1.set_switch_mask(31)

def abyss_bridge():
    cue1.set_switch_mask(63)

def bridge():
    cue1.stop()
    cue2.set_switch_mask(1)
    cue2.start()

def deathsinger():
    cue2.stop()
    cue3.set_switch_mask(1)
    cue3.start()
    bosses_cue = true

def deathsinger_fights():
    cue3.set_switch_mask(3)

def deathsinger_fell():
    cue3.set_switch_mask(11)

# Crota's fight goes on with the cue of the fight before; begun anew, as after a wipe, it has a part of its own.
def crota():
    crota_mask = 16
    if bosses_cue:
        crota_mask = 27
    cue3.set_switch_mask(crota_mask)
    if not bosses_cue:
        cue3.start()
    bosses_cue = false

def sword_is_out():
    cue3.set_switch_mask(crota_mask + 32)

def sword_is_gone():
    cue3.set_switch_mask(crota_mask)

def crota_fell():
    cue3.stop()
    ascent.start()
