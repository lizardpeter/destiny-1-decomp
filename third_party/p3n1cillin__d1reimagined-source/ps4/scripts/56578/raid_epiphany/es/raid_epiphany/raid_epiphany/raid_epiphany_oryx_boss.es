# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_oryx_boss.es
#
# Oryx: the encounter of oryx_boss_phase, in bundle 417565447
# (fnv1("raid_epiphany_oryx_boss")).
#
# He stands off the edge of the arena and goes round it. In a round his fist comes down on one of
# the four plates and leaves a tear in the world there. Whoever steps into it is torn out of the
# world, climbs the platforms that three others hold up for him, and comes back with the relic
# (raid_epiphany_platforms.esu). Four Light-Eater Ogres come meanwhile, one after the other, and
# each leaves a Corrupted Light where it dies; a Tomb Ship brings the Vessel of Oryx, whose aura
# only the bearer of the relic can take. Then Oryx calls upon the Darkness: his chest is open, and
# if it is not hurt enough within some seconds everybody dies of it. If it is, he stands there with
# his chest open for six of his blasts, and in that time the Corrupted Lights are to be detonated:
# they are what takes his health. The bursts kill whoever is not in the aura. Hurt, he falls, and
# comes back in the middle; unhurt he "regains the favor of the Darkness". Before the next round
# there is either no standing still for anybody, or his other world and the Shade in it.
#
# What a Corrupted Light does (four seconds beside it, the burst some seconds later, a sixteenth of
# his health), how much his chest takes, the stun and the aura are the client's own; it says who
# took the aura, who stepped into the tear, and that a burst hit him.
#
# From one run of the original (one run is an example: seven rounds, two of them the end of an
# attempt): the rows, the order, the squads, their tasks and places, the seconds (open values,
# marked), the temperaments, the effects and whom they go on. Ours, for that run does not tell:
# which plate is first (there one of two), that the tear is for the first who steps into it, that
# the rain comes after an attempt's first round and his other world after every other one, that
# each corner has a Centurion by the toss of a coin and two of them at most, that a wipe somebody
# lives through is followed by the next round, and what the end of the enrage_timer does (nothing).
# Rows that stayed empty in it are left out: aura_knight_spawner's squad, sq_berserker_knight (the
# hard raid's), blight[n].sq_taken, oryx.p_dead_king, om_off_ziggurat's effect, o_zoom_to_object.

@activity_bundle(0x18E38B07)
objective obj_bomb_ogres
objective obj_aura_knights
objective obj_skivers
objective obj_chimera
objective obj_lurk
objective obj_anchor_adds
static_array<squad, 4> sq_bomb_ogre
static_array<squad, 4> sq_anchor_add
static_array<squad, 4> sq_lurk
static_array<squad, 4> sq_lurk_turret
static_array<squad, 6> sq_skivers
static_array<squad, 4> sq_chimera
squad sq_aura_knight
squad sq_dropship
squad_member sq_dropship__pilot
control_point_set cps_dropship_entry
control_point_set cps_dropship_exit
static_array<performance, 4> p_bomb_ogre_puddle_spawn
static_array<performance, 4> p_berserker_knight_puddle_spawn
static_array<raid_epiphany_blight, 10> blight
static_array<raid_epiphany_portal, 4> portal
raid_epiphany_oryx oryx
raid_epiphany_platforms platforms
object o_lure
object no_taken_fx
object o_missile_barrage_spawner
device d_taken_fx
player_trigger pt_start_encounter
timer enrage_timer
object_filter of_aura_invincibility
object_filter of_aura_invincibilility_player
hop_on ho_aura_invincibility
hop_on ho_aura_invincibility_player
hop_on ho_wipe
incident_listener from_vessel
incident_listener from_tear
incident_listener from_lights
incident_listener feed
static_array<int, 4> anchors
static_array<bool, 4> ogre_is_out
static_array<bool, 4> thrall_on_the_way
bool awake = false
bool fallen = false
bool struck = false
int rounds = 0
int over = 0

@startup()
script ss_oryx_boss():
    for i in range(0, 4):
        sq_bomb_ogre[i].set_objective(obj_bomb_ogres)
        sq_bomb_ogre[i].set_task(i)
        sq_anchor_add[i].set_objective(obj_anchor_adds)
        sq_anchor_add[i].set_task(i)
        sq_lurk[i].set_objective(obj_lurk)
        sq_lurk[i].set_task(2 * i)
        sq_lurk_turret[i].set_objective(obj_lurk)
        sq_lurk_turret[i].set_task(2 * i + 1)
        sq_chimera[i].set_objective(obj_chimera)
        sq_chimera[i].set_task(2 * i + 1)
    for i in range(0, 6):
        sq_skivers[i].set_objective(obj_skivers)
    sq_aura_knight.set_objective(obj_aura_knights)
    sq_aura_knight.activate_temperament("0x1C156076")
    oryx.pocket_dimension.build()

# The arena as it is before anybody touches the lure.
def begin():
    for i in range(0, 4):
        p_bomb_ogre_puddle_spawn[i].start_performance("spawn_ogre_puddle", "complete")
        p_berserker_knight_puddle_spawn[i].start_performance("0x10CD10A6", "complete")
    no_taken_fx.create()
    d_taken_fx.set_device_position(0.3)
    ho_aura_invincibility.set_filter(of_aura_invincibility)
    ho_aura_invincibility_player.set_filter(of_aura_invincibilility_player)
    of_aura_invincibility.add(sq_aura_knight)
    oryx.pocket_dimension.marks(oryx.sq_dead_king)
    for i in range(0, 4):
        oryx.pocket_dimension.marks(platforms.o_receptacle[i])
    platforms.begin()
    from_vessel.listen_for("0x5AD851CA")
    from_tear.listen_for("0x6DC1D54B")
    from_lights.listen_for("0x6FD17577")
    o_lure.create()
    sc_oryx.wake()

def is_awake():
    return awake

def cleared():
    return fallen

script sc_oryx():
    pt_start_encounter.reset()
    sleep_until(pt_start_encounter.is_triggered(), 0.25)
    awake = true
    o_lure.set_device_position(1)
    d_taken_fx.set_device_position(1)
    sc_lure_goes.wake()
    oryx.begin()
    oryx.until_idle()
    oryx.goes_to(3)
    oryx.until_idle()
    oryx.stands_fast()
    enrage_timer.reset(900)                    # open value: from the one run; its end does nothing
    enrage_timer.start()
    first_of_the_taken()
    oryx.holds_on(false)
    d_taken_fx.set_device_position(0.1)
    sc_aura.wake()
    sc_lights.wake()
    over = mathlib.random_int_inclusive(0, 3)
    while true:
        play_round()
        if oryx.health() <= 0.02:
            last_stand()
            return
        between()
        over = (over + mathlib.random_int_inclusive(1, 3)) % 4

script sc_lure_goes():
    sleep(3.8)                                 # open value
    o_lure.delete_object()

# --- One round ---

def play_round():
    places = [4, 2, 1, 5]                      # beside the plate his fist comes down on
    rounds = rounds + 1
    he_goes_to(places[over])
    platforms.start_round(over)
    oryx.does(oryx.strikes)
    sc_tear.restart()
    oryx.until_done()
    oryx.rests()
    sc_ogres.restart()
    sc_corners.restart()
    sc_ship.restart()
    for i in range(0, 6):
        blast()
    oryx.until_idle()
    oryx.does(oryx.strikes)
    sc_tear_closes.restart()
    oryx.until_done()
    oryx.rests()
    d_taken_fx.set_device_position(0.5)
    sc_thrall.restart()
    oryx.until_idle()
    if he_calls():
        if his_chest_stays_open():
            he_falls()
        else:
            he_regains()

# From one place to the next, and he is at each of them for a moment.
def he_goes_to(there):
    while oryx.is_at() != there:
        oryx.goes_to(oryx.next_step(there))
        oryx.until_idle()

def blast():
    oryx.until_idle()
    oryx.does(oryx.blasts)
    oryx.until_done()
    oryx.rests()

# --- The tear ---

script sc_tear():
    while from_tear.next_player() != "":       # (from the round before)
        sleep(0.5)
    sleep(6)                                   # open value: his fist is down
    portal[over].open()
    torn = ""
    while true:
        player = from_tear.next_player()
        if player == "?":
            player = platforms.somebody()
        if player != "" and not platforms.relic_is_taken() and (torn == "" or platforms.is_down(torn)):
            torn = player
            platforms.tear(player)
        if player == "":
            sleep(0.5)

# With his second blow the tear is gone, and who is still torn is let go.
script sc_tear_closes():
    sleep(6)                                   # open value
    sc_tear.kill()
    feed.announce("0x53E17805")
    sleep(0.9)
    portal[over].close()

# --- The ogres, and who comes when one of them is dead ---

script sc_ogres():
    for i in range(0, 4):
        anchors[i] = 0
        ogre_is_out[i] = false
    left = 2
    for i in range(0, 4):
        n = (over + i) % 4
        if left > 0 and mathlib.random_int_inclusive(0, 1) == 1:
            anchors[n] = 1
            left = left - 1
        sq_bomb_ogre[n].reinforce(1)
        sleep(1)
        ogre_is_out[n] = true
        sleep(5)                               # open value

script sc_corners():
    while true:
        for n in range(0, 4):
            if ogre_is_out[n] and sq_bomb_ogre[n].alive_count() == 0:
                ogre_is_out[n] = false
                sc_corner(n)
        sleep(0.5)

def sc_corner(n):
    if n == 0:
        sc_corner_0.restart()
    elif n == 1:
        sc_corner_1.restart()
    elif n == 2:
        sc_corner_2.restart()
    else:
        sc_corner_3.restart()

script sc_corner_0():
    acolytes(0, 1)

script sc_corner_1():
    acolytes(1, 0)

script sc_corner_2():
    acolytes(2, 3)

script sc_corner_3():
    acolytes(3, 2)

# Two Acolytes out of the blight there. With a Centurion they bring an Eye along; without one they
# put one down themselves, in an attempt's first round only, and then again once it is gone.
def acolytes(n, out_of):
    blight[out_of].open()
    sleep(4)                                   # open value
    those = [sq_lurk[n]]
    if anchors[n] == 1:
        those = [sq_lurk[n], sq_lurk_turret[n], sq_anchor_add[n]]
    for sq in those:
        sq.activate_temperament("0x1EB290E3")
        sq.reinforce(1)
    sq_lurk[n].reinforce(1)                    # (two of them)
    sleep(1.8)                                 # open value
    for sq in those:
        sq.deactivate_temperament("0x1EB290E3")
    without = 9 - 9 * anchors[n]
    while rounds == 1 and sq_lurk[n].alive_count() > 0:
        if sq_lurk_turret[n].alive_count() > 0:
            without = 0
        else:
            without = without + 1
        if without >= 10:                      # open value
            sq_lurk[n].drop_squad(sq_lurk_turret[n], 1)
            without = 0
        sleep(1)

# --- The Tomb Ship and the Vessel ---

command_script cs_ship_comes():
    snap_to(cps_dropship_entry, 0)
    ability("dropship", "enter_continue")
    move_to(cps_dropship_entry, 1, true)

command_script cs_ship_goes():
    move_to(cps_dropship_exit, 0, false)
    move_to(cps_dropship_exit, 1, false)
    ability("dropship", "exit_1")

script sc_ship():
    sleep(4)                                   # open value
    of_aura_invincibility.clear()
    of_aura_invincibility.add(sq_aura_knight)
    sq_aura_knight.set_task(6)
    sq_dropship__pilot.place()
    sq_dropship__pilot.execute(cs_ship_comes())
    sleep(2)
    sleep_until_timeout(not ship_is_flying(), 18)
    sq_dropship__pilot.drop_squad(sq_aura_knight)
    sleep(2)                                   # open value
    sq_dropship__pilot.execute(cs_ship_goes())

def ship_is_flying():
    return sq_dropship__pilot.get_command_script_state() == e_command_script_state.executing

# The aura goes to who took it, and what was left of the relic is gone.
script sc_aura():
    while true:
        thief = from_vessel.next_player()
        if thief != "":
            if thief == "?":
                thief = platforms.last_bearer()
            of_aura_invincibility.clear()
            of_aura_invincibilility_player.clear()
            of_aura_invincibilility_player.add_player(thief)
            platforms.put_away()
            sq_aura_knight.set_task(0)
        else:
            sleep(0.5)

# --- He calls upon the Darkness ---

# True: his chest was hurt enough, and he stands there with it open.
def he_calls():
    feed.announce("0xAEC75482")                # "Oryx calls upon the Darkness"
    oryx.opens_his_chest()
    oryx.does(oryx.calls)
    sleep_until_timeout(his_chest_is_hurt(), 7.2)      # open value
    hurt = his_chest_is_hurt()
    if not hurt:
        ho_wipe.keep_all_players()
    oryx.until_called()
    broken_off = oryx.is_broken_off() or (hurt and not oryx.is_done())     # (neither report came: by his chest)
    oryx.rests()
    feed.announce("0x53E17805")
    if not broken_off:
        after_the_wipe()
    d_taken_fx.set_device_position(0.1)
    return broken_off

# (as far down as its report was when he was broken off in it, five times: an open value; the event itself comes seconds later)
def his_chest_is_hurt():
    return oryx.chest() < 0.85 or oryx.is_broken_off()

def after_the_wipe():
    oryx.closes_his_chest()
    feed.announce("0xE2990213")
    of_aura_invincibilility_player.clear()
    for routine in [sc_thrall, sc_thrall_0, sc_thrall_1, sc_thrall_2, sc_thrall_3, sc_ogres, sc_corners, sc_corner_0, sc_corner_1, sc_corner_2, sc_corner_3]:
        routine.kill()
    everybody_goes()
    sleep(3)
    ho_wipe.clear_filter()
    for i in range(0, 4):
        sq_bomb_ogre[i].deactivate_temperament("0x1FFF4789")

# Six of his blasts, or a burst that hits him. True: it did.
def his_chest_stays_open():
    struck = false
    for i in range(0, 6):
        oryx.patience.allow(oryx.report_at_most)
        sleep_until(oryx.is_idle() or struck or oryx.patience.is_up(), 0.25)
        if not struck:
            oryx.does(oryx.blasts)
            oryx.patience.allow(oryx.report_at_most)
            sleep_until(oryx.is_done() or struck or oryx.patience.is_up(), 0.25)
        if struck:
            return true
        oryx.rests()
    return struck

script sc_lights():
    while true:
        if from_lights.next_player() != "":
            struck = true
        else:
            sleep(0.5)

def he_falls():
    oryx.is_hurt()
    thrall_are_over()
    oryx.rests()
    sleep_until_timeout(oryx.is_idle(), 1)
    oryx.goes_to(0)
    oryx.until_broken_off()
    oryx.closes_his_chest()
    oryx.goes_to(3)
    oryx.recovers()
    the_aura_is_over()
    oryx.until_idle()

def he_regains():
    oryx.closes_his_chest()
    feed.announce("0x05C4EE4F")                # "Oryx regains the favor of the Darkness"
    thrall_are_over()
    oryx.until_idle()
    he_goes_to(3)

def the_aura_is_over():
    of_aura_invincibilility_player.clear()
    platforms.put_away()
    feed.announce("0xE2990213")

# --- Between two rounds ---

def between():
    he_goes_to(3)
    if rounds == 1:
        the_rain()
    else:
        his_other_world()
    for i in range(0, 4):
        if sq_chimera[i].alive_count() > 0:
            sq_chimera[i].kill()
    for i in range(0, 6):
        if sq_skivers[i].alive_count() > 0:
            sq_skivers[i].kill()
    feed.announce("0xE2990213")
    oryx.until_idle()

script sc_rain():
    sleep(3)                                   # open value
    o_missile_barrage_spawner.create()

def the_rain():
    oryx.does(oryx.rains)
    sc_knights.restart()
    sc_rain.restart()
    sleep(25)                                  # open value
    sc_rain.kill()
    o_missile_barrage_spawner.delete_object()
    oryx.is_told_to_end()
    oryx.until_done()
    oryx.rests()

# A Taken Knight on each plate.
script sc_knights():
    for i in [7, 6, 8, 9]:
        blight[i].open()
        sleep(1)
    knights_come([0, 1, 2, 3])

def his_other_world():
    the_aura_is_over()
    for i in range(0, 4):
        sq_bomb_ogre[i].activate_temperament("0x1FFF4789")
    oryx.does(oryx.opens_the_way)
    sc_two_knights.restart()
    sleep(2)                                   # open value
    oryx.pocket_dimension.raise_the_dome()
    oryx.until_the_way_is_open()
    oryx.pocket_dimension.begin()
    sc_thrall_in_turn.restart()
    sleep_until(oryx.pocket_dimension.shade_is_dead(), 0.25)
    oryx.is_told_to_end()
    oryx.pocket_dimension.close()
    oryx.until_done()
    oryx.rests()
    sc_thrall_in_turn.kill()
    sc_two_knights.kill()
    for i in range(0, 4):
        sq_bomb_ogre[i].deactivate_temperament("0x1FFF4789")
    sc_way_is_shut.restart()

script sc_way_is_shut():
    sleep(1.5)                                 # open value
    oryx.pocket_dimension.is_over()

script sc_two_knights():
    blight[6].open()
    blight[7].open()
    knights_come([0, 1])

def knights_come(which):
    sleep(4)                                   # open value
    for i in which:
        sq_chimera[i].activate_temperament("0x1EB290E3")
        sq_chimera[i].reinforce(1)
        sleep(1)
    sleep(1)
    for i in which:
        sq_chimera[i].deactivate_temperament("0x1EB290E3")

script sc_thrall_in_turn():
    while true:
        for i in [0, 4, 1, 5]:
            sq_skivers[i].set_task(0)
            blight[i].open()
            thrall_come(i)
            sleep(1.7)                         # open value

# --- The Taken Thrall ---

# Those he has with him when he comes: out of four blights, and two Knights once seven of the twelve are left.
def first_of_the_taken():
    for sc in [sc_first_0, sc_first_1, sc_first_4, sc_first_5]:
        sc.restart()
        sleep(0.9)                             # open value
    sleep(5)
    sleep_until(first_thrall_left() <= 7, 0.25)
    sc_two_knights.restart()
    sleep(6)
    sleep_until(sq_chimera[0].alive_count() + sq_chimera[1].alive_count() == 0, 0.25)

def first_thrall_left():
    return sq_skivers[0].alive_count() + sq_skivers[1].alive_count() + sq_skivers[4].alive_count() + sq_skivers[5].alive_count()

script sc_first_0():
    first_thrall(0)

script sc_first_1():
    first_thrall(1)

script sc_first_4():
    first_thrall(4)

script sc_first_5():
    first_thrall(5)

def first_thrall(i):
    sq_skivers[i].set_task(5)
    blight[i].open()
    thrall_come(i)

# While his chest is open: three at each corner, and again as soon as they are dead.
script sc_thrall():
    for i in range(0, 4):
        thrall_on_the_way[i] = false
    while true:
        for i in range(0, 4):
            n = (over + i) % 4
            if not thrall_on_the_way[n] and sq_skivers[n].alive_count() == 0:
                thrall_on_the_way[n] = true
                sc_thrall_of(n)
            sleep(1)                           # open value

def sc_thrall_of(n):
    if n == 0:
        sc_thrall_0.restart()
    elif n == 1:
        sc_thrall_1.restart()
    elif n == 2:
        sc_thrall_2.restart()
    else:
        sc_thrall_3.restart()

script sc_thrall_0():
    thrall_of_the_corner(0)

script sc_thrall_1():
    thrall_of_the_corner(1)

script sc_thrall_2():
    thrall_of_the_corner(2)

script sc_thrall_3():
    thrall_of_the_corner(3)

def thrall_of_the_corner(n):
    sq_skivers[n].set_task(n + 1)
    blight[n].open()
    thrall_come(n)
    thrall_on_the_way[n] = false

def thrall_come(i):
    sleep(4)                                   # open value
    sq_skivers[i].activate_temperament("0x1EB290E3")
    sq_skivers[i].reinforce(3)
    sleep(1.8)                                 # open value
    sq_skivers[i].deactivate_temperament("0x1EB290E3")

def thrall_are_over():
    sc_thrall.kill()
    for i in range(0, 4):
        if sq_skivers[i].alive_count() > 0:
            sq_skivers[i].set_task(5)

# --- The end ---

# With nothing left of his health he comes up once more, and calls once more. A call of which neither report comes is made
# again. Ours, and the one place where missing reports end a fight: after five such calls in a row he falls, or the raid
# could never be finished on a client that does not send them. (In the run seen a call took 11 s, and 3.3 s when he was
# broken off in the last one; the maximum of 30 s is well above both.)
def last_stand():
    d_taken_fx.set_device_position(0.5)
    platforms.go()
    everybody_goes()
    feed.announce("0xAEC75482")
    oryx.opens_his_chest()
    unheard = 0                                # calls in a row of which neither report came
    falls = false
    while not falls:
        oryx.does(oryx.last_call)
        oryx.until_called()
        if oryx.is_broken_off():
            falls = true
        elif oryx.is_done():
            unheard = 0
            ho_wipe.keep_all_players()
            sleep(5)                           # open value
            ho_wipe.clear_filter()
        else:
            unheard = unheard + 1
            falls = unheard >= 5
        if not falls:
            oryx.rests()
            oryx.until_idle()
    oryx.dies()
    oryx.rests()
    feed.announce("0xE2990213")
    feed.announce("0xEA055844")
    no_taken_fx.delete_object()
    d_taken_fx.set_device_position(0)
    for i in range(0, 4):
        portal[i].close()
    of_aura_invincibility.clear()
    of_aura_invincibilility_player.clear()
    enrage_timer.stop()
    fallen = true

def everybody_goes():
    for i in range(0, 4):
        sq_bomb_ogre[i].activate_temperament("0x1FFF4789")
        for sq in [sq_bomb_ogre[i], sq_lurk[i], sq_lurk_turret[i], sq_anchor_add[i], sq_chimera[i]]:
            if sq.alive_count() > 0:
                sq.kill()
    for i in range(0, 6):
        if sq_skivers[i].alive_count() > 0:
            sq_skivers[i].kill()
    if sq_aura_knight.alive_count() > 0:
        sq_aura_knight.kill()
