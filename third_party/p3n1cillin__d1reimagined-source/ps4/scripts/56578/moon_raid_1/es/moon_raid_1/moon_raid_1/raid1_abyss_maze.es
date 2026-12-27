# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\moon_raid_1\moon_raid_1\raid1_abyss_maze.es
#
# The Abyss: the encounter of raid1_abyss_maze_phase, in bundle 4146782079
# (fnv1("raid1_abyss_maze")). A dark pit crossed in stages (three grid
# levels, a jump puzzle, a bridge), thrall that wake on triggers, shriekers,
# knights and wizards on the far side and a finale at the sigil that builds
# the last bridge. Authored from the row names and the community's
# description of the D1 raid (darkness, lamps, a bridge, community,
# unverified); the order of the stages is ours: the rows give the pieces
# (grid levels 1 to 3, bridge, finale) but not their order, and the capture
# reports nothing between the Hellmouth's end and the Bridge's start. The
# seven chests are created with the maze (our reading: the chests are in it), and
# so are the lamps (the snare's protections, the six at the last bridge too), the
# last bridge's pieces, hidden.
# The plate at the sigil is live from the start, in its own thread: standing on
# it builds the bridge whatever still lives, and no fight gates the way on
# (ours). Each grid level and each thrall trigger stands on its own, in any
# order. Which squads come, and when, follows one run of the live capture, which
# crossed the bridge to the next phase; its later rows sit two places below
# 56578's and it holds no client report, so the pairing with triggers is ours.
# Left out, as that run never places them: sq_shrieker, sq_shrieker_finale (and
# its left and right), sq_thrall_bridge_farside, sq_ogre_farside,
# sq_knights_finale and sq_thrall_triggered[3].
# The grid triggers and the thrall triggers are declared without a volume: the
# rows name the volumes (tv_grid_upper_level, tv_grid_mid_level, ...) but not
# which belongs to which trigger.
# Not written: the darkness snare (that run sets ho_darkness_snare on of_darkness_snare as
# the maze starts; nobody has seen what it does to a player here, or what takes it off, and
# it could close the crossing), the shrieker timer (sent but never started in that run), the thrall
# spawn machines, ho_kill and ho_invulnerable (that run puts neither on anybody we
# can tell) and ai_avoidance_volume.

@activity_bundle("raid1_abyss_maze")
objective obj_grid
objective obj_knights
objective obj_finale
static_array<squad, 4> sq_thrall
static_array<squad, 6> sq_thrall_triggered
static_array<squad, 4> sq_shrieker
squad sq_thrall_bridge
squad sq_thrall_bridge_farside
squad sq_shrieker_finale
squad_member sq_shrieker_finale__left
squad_member sq_shrieker_finale__right
squad sq_ogres
squad sq_ogre_farside
squad_member sq_ogre_farside__cell_1
static_array<squad, 2> sq_knights
squad sq_knights_finale
static_array<squad, 2> sq_final_wizards
static_array<object, 7> o_chest
static_array<object, 7> o_chest_device_controller
object o_door_device_controller
object o_darkness_snare_protection
static_array<object, 6> o_darkness_snare_protection_bridge
sequence au_hive_wave_announce
encounter_handle moon_raid_1_audio
int first_knight_seconds = 22    # after the Abyss starts, in one run of the original; no trigger is seen
int second_knight_seconds = 52   # after the first
moon_raid_1_abyss_sigil finale_sigil
trigger_volume tv_bridge
player_monitor pm_bridge bind(tv_bridge)
player_monitor pm_check_for_cheese_message
trigger_volume tv_finale_finished
player_trigger pt_finale_finished bind(tv_finale_finished)
player_trigger pt_grid_level_1
player_trigger pt_grid_level_2
player_trigger pt_grid_level_3
static_array<player_trigger, 6> pt_thrall_trigger
moon_raid_1_squadwait cw_0

# The wait on a squad (ours, see moon_raid_1_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_thrall_bridge:
        cw_0.mark()
    pass

def squad_gone(sq):
    if sq == sq_thrall_bridge:
        return cw_0.gone(sq_thrall_bridge, "sq_thrall_bridge", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_thrall_bridge, "sq_thrall_bridge", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("moon_raid_1: no squad report from the game yet in this world: waits hold")

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

@startup()
script ss_abyss():
    for i in range(0, 4):
        sq_thrall[i].set_objective(obj_grid)
    for sq in sq_thrall_triggered:
        sq.set_objective(obj_grid)
    for sq in sq_knights:
        sq.set_objective(obj_knights)
    sq_knights_finale.set_objective(obj_finale)
    sq_shrieker_finale.set_objective(obj_finale)
    sq_ogres.set_objective(obj_finale)

# Called once as the phase starts, ahead of every wait: the arm must not come
# after the party's report.
def arm():
    pt_grid_level_1.reset()
    pt_grid_level_2.reset()
    pt_grid_level_3.reset()
    pt_finale_finished.reset()
    for i in [0, 1, 2, 4, 5]:
        pt_thrall_trigger[i].reset()
    finale_sigil.arm()

def begin():
    sc_abyss.wake()
    sc_grid_1.wake()
    sc_grid_2.wake()
    sc_grid_3.wake()
    sc_triggered_0.wake()
    sc_triggered_1.wake()
    sc_triggered_2.wake()
    sc_triggered_4.wake()
    sc_triggered_5.wake()
    sc_sigil.wake()
    sc_knights.wake()
    sc_audio.wake()

# The thrall that wake as the party passes each trigger (paired by index,
# ours).
script sc_triggered_0():
    sleep_until(pt_thrall_trigger[0].is_triggered())
    sq_thrall_triggered[0].place()

script sc_triggered_1():
    sleep_until(pt_thrall_trigger[1].is_triggered())
    sq_thrall_triggered[1].place()

script sc_triggered_2():
    sleep_until(pt_thrall_trigger[2].is_triggered())
    sq_thrall_triggered[2].place()

script sc_triggered_4():
    sleep_until(pt_thrall_trigger[4].is_triggered())
    sq_thrall_triggered[4].place()

script sc_triggered_5():
    sleep_until(pt_thrall_trigger[5].is_triggered())
    sq_thrall_triggered[5].place()

script sc_abyss():
    o_darkness_snare_protection.create()
    for obj in o_darkness_snare_protection_bridge:
        obj.create()
    au_hive_wave_announce.start()
    for i in range(0, 7):
        o_chest_device_controller[i].create()
        o_chest[i].create()
    # That run has the first thrall up from the start.
    sq_thrall[0].place()

script sc_knights():
    sleep(first_knight_seconds)
    carry_mark(sq_knights[0])
    sq_knights[0].place()
    sleep(second_knight_seconds)
    carry_mark(sq_knights[1])
    sq_knights[1].place()

# The landing's cue; the plate's is a later one and stays.
script sc_audio():
    sleep_until(entered() or finale_sigil.stood_on())
    if not finale_sigil.stood_on():
        moon_raid_1_audio.abyss()

# The grid: three levels, a thrall squad as the party reaches each.
script sc_grid_1():
    sleep_until(pt_grid_level_1.is_triggered())
    sq_thrall[1].place()

script sc_grid_2():
    sleep_until(pt_grid_level_2.is_triggered())
    sq_thrall[2].place()

script sc_grid_3():
    sleep_until(pt_grid_level_3.is_triggered())
    sq_thrall[3].place()

# The finale's plate. That run opens the door and raises the sigil's controller
# together, some 20 s before its bridge builds. What it waited for is not seen;
# ours waits for somebody in the finale's area, or on the plate, so that nobody is
# held. The ogres come as the plate is stood on, and the bridge's thrall as soon as
# the bridge has risen.
script sc_sigil():
    finale_sigil.make()
    o_door_device_controller.create()
    sleep_until(finale_sigil.specops_abyss_bridge.reached() or finale_sigil.stood_on())
    finale_sigil.raise()
    o_door_device_controller.set_device_position(1)
    sleep_until(finale_sigil.stood_on())
    sq_ogres.place()
    moon_raid_1_audio.abyss_finale()
    au_hive_wave_announce.start()
    finale_sigil.specops_abyss_bridge.build()
    moon_raid_1_audio.abyss_bridge_built()
    carry_mark(sq_thrall_bridge)
    sq_thrall_bridge.place()
    sleep_until(group_dead([sq_thrall_bridge]))
    # Ours: that run's build has two squads where 56578 has sq_knights and
    # sq_final_wizards. We read them as the knights (the row types cannot tell),
    # so nothing shows when the wizards come.
    for sq in sq_final_wizards:
        carry_mark(sq)
        sq.place()

# The party is in the Abyss: a tester's session (22 December 2026) entered this monitor 6 s after arriving.
# The host makes a bundle active only for a slice set the client is in; the monitor is the second sign.
def entered():
    return sq_thrall_bridge.area_entered() or pm_check_for_cheese_message.was_entered()

# The party is past the finale: it walked there, whatever still lives.
def cleared():
    return pt_finale_finished.is_triggered()
