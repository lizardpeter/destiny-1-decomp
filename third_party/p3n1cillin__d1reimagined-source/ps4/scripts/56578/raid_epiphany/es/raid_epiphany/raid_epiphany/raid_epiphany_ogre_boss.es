# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_ogre_boss.es
#
# Golgoroth: the encounter of ogre_boss_phase, in bundle 2330447384
# (fnv1("raid_epiphany_ogre_boss")).
#
# The sack above him is shot, and he is there. His Thrall come first, then two sides of
# Acolytes and Knights with a Wizard each, and six more sacks hang in the vault. Who shoots at
# his back for long enough has his Gaze: he turns to that one and shows his belly to the
# others, who stand in the pool a sack let down. It lasts for some twenty seconds, unless
# somebody takes it over before they are up; then the sacks go, and his Hive come again. Once
# most of his health is gone the Hive leave him, and the Taken come instead, and go on
# coming.
#
# From one run of the original (one run is an example): the order, the squads and their
# tasks, the seconds, the temperaments, the effects and whom they go on, the names of the
# intro and the Gaze's two channels. Open values, marked: the seconds, the share of his
# health at which the Taken come (estimated from how long he had been hurt by then), how
# often they are made up for. Not seen in that run and ours: that a Gaze can be taken over,
# and what the end of the enrage_timer does. Rows that stayed empty in it are left out:
# ho_ogre_heal, sq_exploders[3] to [5], sq_visage, seq_wave_callout, pm_dark_artifact,
# o_zoom_to_object.

@activity_bundle(0x8AE7CE18)
objective obj_ultra_ogre
objective obj_waves_right
objective obj_waves_left
objective obj_thrall
objective obj_thrall_left
objective obj_wizards
squad sq_ultra_ogre
squad_member sq_ultra_ogre__boss
@member_counts([{troops: 3, elite: 1}, {troops: 3, elite: 1}, {troops: 1, troops_1: 1, elite: 1}, {troops: 1, troops_1: 1, elite: 1}, {troops: 2, elite: 1}, {troops: 2, elite: 1}])
static_array<squad, 6> sq_waves
static_array<squad, 6> sq_exploders
@member_counts([{thrall: 1, thrall_1: 1, exploder: 1, exploder_1: 1}, {thrall: 1, thrall_1: 1, thrall_2: 1, exploder: 1, exploder_1: 1}, {thrall: 1, thrall_1: 1, exploder: 1, exploder_1: 1}, {thrall: 1, thrall_1: 1, exploder: 1, exploder_1: 1}])
static_array<squad, 4> sq_denial_thrall
@member_counts([{thrall: 3}, {thrall: 3}, {thrall: 3}, {thrall: 3}])
static_array<squad, 4> sq_denial_taken_thrall
static_array<squad, 2> sq_wizard
raid_epiphany_ogre_pool boss_pool
static_array<raid_epiphany_ogre_pool, 6> hardmode_pool
static_array<raid_epiphany_blight, 4> blight
object o_chamber_spell_controller
performance p_ultra_ogre_intro
performance ps_thrall_glyph1
performance ps_thrall_glyph2
performance ps_thrall_glyph3
performance ps_thrall_glyph4
performance ps_thrall_glyph5
performance ps_thrall_glyph6
performance ps_thrall_glyph7
performance ps_thrall_glyph8
timer enrage_timer
trigger_volume tv_quarantine_area
player_trigger pt_quarantine_area bind(tv_quarantine_area)
object_filter of_boss
object_filter of_ultra_ogre
object_filter of_clear
object_filter of_taunted
object_filter of_all_players
object_filter of_ultra_ogre_aggro
object_filter of_ogre_suppression_effect
hop_on ho_invincibility
hop_on ho_taunted
hop_on ho_ogre_blind_enrage
hop_on ho_wipe
incident_listener gaze
incident_listener feed
bool awake = false
bool fallen = false
bool taken = false
bool gazes = false
bool gaze_is_over = false
bool came_at_all = false
string heard = ""

@startup()
script ss_ogre_boss():
    sq_ultra_ogre.set_objective(obj_ultra_ogre)
    for sq in [sq_waves[0], sq_waves[3], sq_waves[4]]:
        sq.set_objective(obj_waves_left)
    for sq in [sq_waves[1], sq_waves[2], sq_waves[5]]:
        sq.set_objective(obj_waves_right)
    for sq in [sq_denial_thrall[0], sq_denial_thrall[2]]:
        sq.set_objective(obj_thrall)
        sq.set_task(6)
    for sq in [sq_denial_thrall[1], sq_denial_thrall[3]]:
        sq.set_objective(obj_thrall_left)
        sq.set_task(0)
    for sq in sq_denial_taken_thrall:
        sq.set_objective(obj_thrall)
        sq.set_task(6)
    for i in range(0, 3):
        sq_exploders[i].set_objective(obj_thrall)
        sq_exploders[i].set_task(i)
    for sq in sq_wizard:
        sq.set_objective(obj_wizards)
        sq.activate_temperament("0x162A654A")
    for sq in sq_waves:
        sq.set_task(0)
        sq.activate_temperament("0x162A654A")
    sq_wizard[0].set_task(1)
    sq_wizard[1].set_task(0)
    of_boss.add(sq_ultra_ogre)
    of_ultra_ogre.add(sq_ultra_ogre)
    of_all_players.add_all_players()
    of_ultra_ogre_aggro.add_status("ultra_ogre_aggro")
    of_ogre_suppression_effect.add_status("0xBC391E1D")

def begin():
    for glyph in [ps_thrall_glyph1, ps_thrall_glyph2, ps_thrall_glyph3, ps_thrall_glyph4, ps_thrall_glyph5, ps_thrall_glyph6, ps_thrall_glyph7, ps_thrall_glyph8]:
        glyph.start_performance("0x10CD10A6", "0x9CD3EB24")
    sq_ultra_ogre__boss.set_control_flag(8, true)
    sq_ultra_ogre__boss.listen_for_event("0x1CC2E75A")
    gaze.listen_for("0x8691556E")
    boss_pool.hang(false)
    sc_golgoroth.wake()

def is_awake():
    return awake

def cleared():
    return fallen

def the_taken_are_here():
    return taken

script sc_golgoroth():
    # Stand-in, ours: shots at a sack do nothing in this build yet, so after three minutes the first
    # one goes by itself and he wakes. Shot, he wakes at once.
    sleep_until_timeout(boss_pool.is_shot(), 180)
    boss_pool.go()
    sleep(0.5)
    awake = true
    c_lifetime_script_utilities.get_lifetime_sensor().set_quarantine(32, tv_quarantine_area, "raid_epiphany_chamber")
    o_chamber_spell_controller.create()
    enrage_timer.reset(600)                    # open value: from the one run; what its end does is ours
    enrage_timer.start()
    sq_ultra_ogre__boss.set_control_flag(16, false)
    ho_invincibility.set_filter(of_boss)
    sq_ultra_ogre.set_task(0)
    sq_ultra_ogre.place()
    sq_ultra_ogre__boss.place()                # (its flags went out before it was there, so it waits for its own)
    p_ultra_ogre_intro.start_performance("0x3537CA5B", "0x9CD3EB24")
    sc_fall.wake()
    sc_enrage.wake()
    sc_thrall.restart()
    sleep(11)
    ho_invincibility.clear_filter()
    sq_ultra_ogre__boss.set_control_flag(16, true)
    sc_gaze.wake()
    sc_taken.wake()
    sleep(16)
    sc_waves.restart()
    sleep(2)
    sc_sacks.restart()

# --- The Hive ---

script sc_thrall():
    sleep(1)
    for sq in sq_denial_thrall:
        sq.respawn()
        sleep(3)

script sc_waves():
    sq_waves[0].respawn()
    sq_waves[1].respawn()
    for sq in sq_wizard:
        sq.respawn()
    sleep(8)
    sq_waves[4].respawn()
    sq_waves[5].respawn()
    sleep(3)
    sq_waves[2].respawn()
    sleep(3)
    sq_waves[3].respawn()

# Exploders while somebody has his Gaze, every fifteen seconds, and once more after it.
script sc_exploders():
    while gazes:
        sleep(15)
        for i in range(0, 3):
            sq_exploders[i].reinforce(1)

# --- The sacks ---

script sc_sacks():
    for i in range(0, 6):
        hardmode_pool[i].hang(true)
        if i % 2 == 1:
            sleep(0.5)

# Stand-in, ours: shots at a sack do nothing in this build yet, so when somebody has his Gaze and
# no sack of this round was shot, one bursts by itself: a pool to hurt him from.
def one_bursts():
    for pool in hardmode_pool:
        if pool.is_shot():
            return
    for pool in hardmode_pool:
        if pool.hangs():
            pool.burst()
            return

def sacks_go():
    for pool in hardmode_pool:
        pool.go()

# --- The Gaze ---

# Somebody has his Gaze. The client names him; if it only says that it came to this, it is one of those who stand there.
def is_taken():
    if heard == "":
        heard = gaze.next_player()
        if heard == "" and sq_ultra_ogre__boss.event_has_come("0x1CC2E75A"):
            if came_at_all:
                heard = "?"
            else:
                came_at_all = true             # (his name has a moment to come as well)
    return heard != ""

script sc_gaze():
    while true:
        sleep_until(is_taken(), 0.25)
        gazes = true
        sc_exploders.restart()
        one_bursts()
        while heard != "":
            player = heard
            if player == "?":
                pt_quarantine_area.reset()
                sleep_until_timeout(pt_quarantine_area.tripped_by() != "", 3)
                player = pt_quarantine_area.tripped_by()
            he_looks_at(player)
            heard = ""
            came_at_all = false
            sc_gaze_time.restart()
            sleep_until(is_taken() or gaze_is_over, 0.25)
        he_looks_away()

script sc_gaze_time():
    gaze_is_over = false
    sleep(21)                                  # open value
    gaze_is_over = true

def he_looks_at(player):
    sq_ultra_ogre__boss.listen_for_event("0x1CC2E75A")
    of_taunted.clear()
    if player == "?" or player == "":
        of_taunted.add_all_players()
    else:
        of_taunted.add_player(player)
    ho_taunted.set_filter_once(of_taunted)
    feed.announce("0x1FAB2962")                # "Golgoroth focuses his rage"
    sq_ultra_ogre__boss.set_channel_scalar("0x851896B5", 1)
    sc_turn.restart()

def he_looks_away():
    gazes = false
    of_taunted.clear()
    ho_taunted.set_filter(of_clear)
    feed.announce("0x11BCA53E")                # "Failed to capture Golgoroth's Gaze"
    sq_ultra_ogre__boss.set_channel_scalar("0x851896B5", 0)
    sc_turn.restart()
    sc_again.restart()

# What this channel does is not known; it is up for a while at either end of a Gaze.
script sc_turn():
    sq_ultra_ogre__boss.set_channel_scalar("0x43EB439D", 1)
    if gazes:
        sleep(5.3)
    else:
        sleep(10.2)
    sq_ultra_ogre__boss.set_channel_scalar("0x43EB439D", 0)

# And from the beginning.
script sc_again():
    sleep(0.5)
    sacks_go()
    if taken:
        sleep(10.8)
    else:
        sc_thrall.restart()
        sleep_until_timeout(taken, 20)
        if not taken:
            sc_waves.restart()
            sleep(2)
    sc_sacks.restart()

# --- The Taken ---

script sc_taken():
    sleep_until(sq_ultra_ogre__boss.get_health_fraction() <= 0.34, 0.25)      # open value: about a third
    taken = true
    sc_thrall.kill()
    sc_waves.kill()
    for squads in [sq_waves, sq_wizard, sq_denial_thrall, sq_exploders]:
        for sq in squads:
            sq.activate_temperament("0x1FFF4789")
    sleep(4.8)
    for i in range(0, 4):                      # (by number: other encounters have more of that name)
        blight[i].open()
    sleep(4)
    for sq in sq_denial_taken_thrall:
        sq.activate_temperament("0x1EB290E3")
        sq.respawn()
    sleep(2)
    for sq in sq_denial_taken_thrall:
        sq.deactivate_temperament("0x1EB290E3")
    while true:                                # ours: whoever is missing, every eight seconds
        sleep(8)
        for sq in sq_denial_taken_thrall:
            if sq.alive_count() <= 1:
                sq.respawn()

# --- The end ---

script sc_enrage():
    sleep_until(enrage_timer.is_expired())
    ho_ogre_blind_enrage.set_filter(of_all_players)
    sleep(10)
    ho_wipe.keep_all_players()
    sleep(5)                                   # open value
    ho_wipe.clear_filter()

script sc_fall():
    sleep_until(not sq_ultra_ogre__boss.is_alive(), 0.1)
    for part in [sc_golgoroth, sc_enrage, sc_thrall, sc_waves, sc_sacks, sc_gaze, sc_gaze_time, sc_turn, sc_again, sc_taken]:
        part.kill()
    gazes = false
    fallen = true
    feed.announce("0x228E8B7D")
    sq_ultra_ogre__boss.stop_listening("0x1CC2E75A")
    c_lifetime_script_utilities.get_lifetime_sensor().clear_quarantine()
    for sq in sq_denial_taken_thrall:
        if sq.alive_count() > 0:
            sq.kill()
    sacks_go()
    ho_taunted.clear_filter()
    sleep(3.7)
    ho_ogre_blind_enrage.set_filter(of_clear)
    ho_wipe.clear_filter()
    sleep(5.6)
    sc_exploders.kill()
    for squads in [sq_waves, sq_wizard, sq_denial_thrall, sq_exploders]:
        for sq in squads:
            if sq.alive_count() > 0:
                sq.kill()
    o_chamber_spell_controller.delete_object()
