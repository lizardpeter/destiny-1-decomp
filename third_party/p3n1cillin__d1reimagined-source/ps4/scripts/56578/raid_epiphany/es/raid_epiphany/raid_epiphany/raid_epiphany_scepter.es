# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_scepter.es
#
# The Daughters of Oryx: the encounter of scepter_phase, in bundle 2305676453
# (fnv1("raid_epiphany_scepter")).
#
# Both stand on their pillars, each under an aura of her own that nothing gets through. In a
# round one of the party is torn out of the world, three others hold the plates that make the
# platforms appear for him, and he climbs to the relic (raid_epiphany_platforms.esu). With the
# first plate one of the Daughters begins her song: a minute later whoever is not under an aura
# dies of it. With the relic he can take a Daughter's aura from her (the client says who did,
# and from which): it is his from then on and keeps whoever is close to him, and she can be
# hurt. The Taken come out of three blights meanwhile, and snipers at the edge.
#
# From one run of the original (one run is an example, two rounds): the rows, their order, the
# squads and their tasks, the seconds (open values, marked), the temperaments, the effects and
# whom they go on. In it the first of them sang in both rounds, in the second alone; the other
# one's aura was taken first. Not seen, and ours: that they take turns while both live, that a
# Daughter who lived through a round has her aura again in the next, that nobody dies of a song
# whose singer is dead, that somebody else is torn when the one who was torn dies.
# Rows that stayed empty in it are left out: sq_thrall_glyph[1] to [3], blight[n].sq_taken,
# ho_darkness_mode, of_clear, o_test_relic, pt_reapply_twin_auras (armed, and nothing seen of it).

@activity_bundle(0x896DD4A5)
objective obj_main
squad sq_twin1
squad_member sq_twin1__twin1
squad sq_twin2
squad_member sq_twin2__twin2
static_array<squad, 4> sq_thrall_glyph
@member_counts([{0xC32D2B99: 1, 0x88BBDD8B: 3}, {0xDDAD9C63: 1, 0x88BBDD8B: 3}, {0x88BBDD8B: 3, 0xDDAD9C63: 1}])
static_array<squad, 3> sq_death_squad
@member_counts([{0x0CB0E69A: 2}, {0x0CB0E69A: 2}, {0x0CB0E69A: 2}])
static_array<squad, 3> sq_turrets
static_array<raid_epiphany_blight, 3> blight
raid_epiphany_platforms scepter_platforms
raid_epiphany_sniper_nest scepter_sniper
performance ps_raid_boss_twin1
performance ps_raid_boss_twin2
performance ps_thrall_glyph1
performance ps_thrall_glyph2
performance ps_thrall_glyph3
performance ps_thrall_glyph4
object no_twin_a_wipe
object no_twin_b_wipe
object no_taken_fx
device d_taken_fx
object o_twin_knockback_a
object o_twin_knockback_b
player_monitor pm_twin_knockback_a
player_monitor pm_twin_knockback_b
trigger_volume tv_quarantine_volume
player_trigger pt_encounter_start
object_filter of_knockback_a
object_filter of_knockback_b
object_filter of_twin_aura_a
object_filter of_twin_aura_b
object_filter of_player_aura_a
object_filter of_player_aura_b
hop_on ho_twin_aura_a
hop_on ho_twin_aura_b
hop_on ho_player_aura_a
hop_on ho_player_aura_b
hop_on ho_twin_a_wipe
hop_on ho_twin_b_wipe
incident_listener from_twin1
incident_listener from_twin2
incident_listener feed
bool awake = false
bool fallen = false
int rounds = 0
int singer = -1
static_array<bool, 2> posing

@startup()
script ss_scepter():
    for sq in [sq_twin1, sq_twin2]:
        sq.set_objective(obj_main)
        sq.activate_temperament("0xDD8ADC08")
        sq.activate_temperament("0x9D133494")
    sq_twin1.set_task(1)
    sq_twin2.set_task(2)
    for i in range(0, 3):
        sq_death_squad[i].set_objective(obj_main)
        sq_death_squad[i].set_task(0)
        sq_turrets[i].set_objective(obj_main)
        sq_turrets[i].set_task(0)
    for i in range(0, 4):
        sq_thrall_glyph[i].set_objective(obj_main)
    sq_thrall_glyph[0].set_task(3)
    of_twin_aura_a.add(sq_twin1)
    of_twin_aura_b.add(sq_twin2)
    for of_knockback in [of_knockback_a, of_knockback_b]:
        of_knockback.add_all_players()
        of_knockback.leave_out_status("0xA1C117C2")    # not who has the relic

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_twin1.area_entered()

# Both of them are there before anybody comes.
def begin():
    for glyph in [ps_thrall_glyph1, ps_thrall_glyph2, ps_thrall_glyph3, ps_thrall_glyph4]:
        glyph.start_performance("0x10CD10A6", "0x9CD3EB24")
    no_taken_fx.create()
    d_taken_fx.set_device_position(0.3)
    pm_twin_knockback_a.set_filter(of_knockback_a)
    pm_twin_knockback_b.set_filter(of_knockback_b)
    ho_twin_aura_a.set_filter(of_twin_aura_a)
    ho_twin_aura_b.set_filter(of_twin_aura_b)
    ho_player_aura_a.set_filter(of_player_aura_a)
    ho_player_aura_b.set_filter(of_player_aura_b)
    sq_twin1.respawn()
    sq_twin2.respawn()
    pose()
    scepter_platforms.begin()
    from_twin1.listen_for("0x048A3CC8")
    from_twin2.listen_for("0xBC2E6FD1")
    sc_daughters.wake()

def is_awake():
    return awake

def cleared():
    return fallen

def is_dead(who):
    if who == 0:
        return not sq_twin1__twin1.is_alive()
    return not sq_twin2__twin2.is_alive()

script sc_daughters():
    pt_encounter_start.reset()
    sleep_until(pt_encounter_start.is_triggered(), 0.25)
    awake = true
    c_lifetime_script_utilities.get_lifetime_sensor().set_quarantine(120, tv_quarantine_volume, "raid_epiphany_scepter")
    scepter_sniper.begin()
    sc_fall.wake()
    sc_brands.wake()
    sc_glyphs.wake()
    sc_eyes.wake()
    sleep(7)                                   # open value
    over = mathlib.random_int_inclusive(0, 3)
    while true:
        play_round(over)
        over = (over + mathlib.random_int_inclusive(1, 3)) % 4

def play_round(over):
    feed.announce("0xFFA6E184")
    feed.announce("0x349C993C")
    of_player_aura_a.clear()
    of_player_aura_b.clear()
    if rounds > 0:
        aura_again()
    singer = rounds % 2
    if is_dead(singer):
        singer = 1 - singer
    rounds = rounds + 1
    sleep(0.5)
    scepter_platforms.start_round(over)
    sleep(0.5)
    sc_torn.restart()
    sleep_until(scepter_platforms.is_begun(), 0.1)
    sc_taken.restart()
    song()
    sc_taken.kill()

# --- Who is torn ---

script sc_torn():
    player = ""
    while not scepter_platforms.relic_is_taken():
        player = scepter_platforms.somebody()
        if player != "":
            scepter_platforms.tear(player)
            sleep_until(scepter_platforms.relic_is_taken() or scepter_platforms.is_down(player), 0.5)
        sleep(0.5)

# --- The song ---

def song():
    begin_to_sing()
    sc_thrown_off.restart()
    sleep_until_timeout(is_dead(singer), 57)   # open value
    scepter_sniper.sink()
    if not is_dead(singer):
        sleep_until_timeout(is_dead(singer), 3)
    if not is_dead(singer):
        feed.announce("0xC8DA8A6F")
        sleep(1)
    sc_thrown_off.kill()
    ended = is_dead(singer)
    end_of_song()
    if not ended:
        sc_wipe.restart()
        sleep(6.7)                             # open value
    feed.announce("0xE2990213")
    sleep(1)

def begin_to_sing():
    if singer == 0:
        no_twin_a_wipe.create()
        sq_twin1.activate_temperament("0x14B2C8ED")
    else:
        no_twin_b_wipe.create()
        sq_twin2.activate_temperament("0x14B2C8ED")
    let_go(singer)

def end_of_song():
    no_twin_a_wipe.delete_object()
    no_twin_b_wipe.delete_object()
    sq_twin1.deactivate_temperament("0x14B2C8ED")
    sq_twin2.deactivate_temperament("0x14B2C8ED")
    feed.announce("0xF67B35FE")
    feed.announce("0x53E17805")
    pose()

# On everybody; who is under an aura lives through it.
script sc_wipe():
    wipes = [ho_twin_a_wipe, ho_twin_b_wipe]
    which = singer
    wipes[which].keep_all_players()
    sleep(9.8)                                 # open value
    wipes[which].clear_filter()

# While she sings nobody stays beside her who has not the relic.
script sc_thrown_off():
    beside = [pm_twin_knockback_a, pm_twin_knockback_b]
    blasts = [o_twin_knockback_a, o_twin_knockback_b]
    while true:
        sleep_until(beside[singer].test_any_inside(), 0.25)
        blasts[singer].delete_object()
        blasts[singer].create()
        sleep_until(not beside[singer].test_any_inside(), 0.25)

# How they stand while they do nothing else.
def pose():
    twins = [ps_raid_boss_twin1, ps_raid_boss_twin2]
    for who in range(0, 2):
        if not posing[who]:
            twins[who].start_performance("0xDA10E2CB", "0x9CD3EB24")
            posing[who] = true

def let_go(who):
    twins = [ps_raid_boss_twin1, ps_raid_boss_twin2]
    if posing[who]:
        twins[who].stop_performance()
        posing[who] = false

# --- The auras ---

script sc_brands():
    while true:
        thief = from_twin1.next_player()
        if thief != "":
            aura_goes(0, thief)
        thief = from_twin2.next_player()
        if thief != "":
            aura_goes(1, thief)
        sleep(0.5)

# If the client does not say who took it, it was whoever had the relic.
def aura_goes(who, thief):
    if thief == "?":
        thief = scepter_platforms.last_bearer()
    if who == 0:
        of_twin_aura_a.clear()
        of_player_aura_a.clear()
        of_player_aura_a.add_player(thief)
    else:
        of_twin_aura_b.clear()
        of_player_aura_b.clear()
        of_player_aura_b.add_player(thief)
    let_go(who)
    scepter_platforms.put_away()

def aura_again():
    if not is_dead(0):
        of_twin_aura_a.clear()
        of_twin_aura_a.add(sq_twin1)
    if not is_dead(1):
        of_twin_aura_b.clear()
        of_twin_aura_b.add(sq_twin2)

# --- The Taken ---

script sc_taken():
    sc_first_blight.restart()
    sleep(15.4)                                # open value
    scepter_sniper.rise()
    sleep(10.8)                                # open value
    sc_second_blight.restart()
    sc_third_blight.restart()

script sc_first_blight():
    out_of_the_blight(0)

script sc_second_blight():
    out_of_the_blight(1)

script sc_third_blight():
    out_of_the_blight(2)

# Four of them, who stand still at first; one of the four puts down two Eyes.
def out_of_the_blight(i):
    blight[i].open()
    sleep(4.2)                                 # open value
    sq_death_squad[i].activate_temperament("0x1EB290E3")
    sq_death_squad[i].respawn()
    sleep(1.8)
    sq_death_squad[i].deactivate_temperament("0x1EB290E3")
    sleep(1)
    sq_death_squad[i].drop_squad(sq_turrets[i])

# And one Eye more once both are gone and somebody is left to put it down.
script sc_eyes():
    without = [0, 0, 0]
    while true:
        for i in range(0, 3):
            if sq_death_squad[i].alive_count() > 0 and sq_turrets[i].alive_count() == 0:
                without[i] = without[i] + 1
            else:
                without[i] = 0
            if without[i] >= 9:                # open value
                sq_death_squad[i].drop_squad(sq_turrets[i], 1)
                without[i] = 0
        sleep(1)

# The Thrall of the glyph: from the first plate on, whoever is missing comes again every ten seconds.
script sc_glyphs():
    sleep_until(scepter_platforms.is_begun(), 0.1)
    sleep(6.8)                                 # open value
    while true:
        if sq_thrall_glyph[0].alive_count() < 3:
            sq_thrall_glyph[0].respawn()
        sleep(10)                              # open value

# --- The end ---

script sc_fall():
    sleep_until(is_dead(0) and is_dead(1), 0.1)
    for part in [sc_daughters, sc_torn, sc_brands, sc_glyphs, sc_eyes, sc_taken, sc_first_blight, sc_second_blight, sc_third_blight, sc_thrown_off, sc_wipe]:
        part.kill()
    for i in range(0, 3):
        blight[i].shut()
        for sq in [sq_death_squad[i], sq_turrets[i]]:
            if sq.alive_count() > 0:
                sq.kill()
    if sq_thrall_glyph[0].alive_count() > 0:
        sq_thrall_glyph[0].kill()
    scepter_sniper.sink()
    feed.announce("0xC8B9FC2C")
    feed.announce("0x53E17805")
    feed.announce("0xF67B35FE")
    feed.announce("0xE2990213")
    no_twin_a_wipe.delete_object()
    no_twin_b_wipe.delete_object()
    ho_twin_a_wipe.clear_filter()
    ho_twin_b_wipe.clear_filter()
    sleep(4)                                   # open value
    scepter_platforms.go()
    no_taken_fx.delete_object()
    of_player_aura_a.clear()
    of_player_aura_b.clear()
    sleep(2.2)                                 # open value
    feed.announce("0xC8B9FC2C")
    feed.announce("0xF67B35FE")
    feed.announce("0x53E17805")
    feed.announce("0xFFA6E184")
    c_lifetime_script_utilities.get_lifetime_sensor().clear_quarantine()
    fallen = true
