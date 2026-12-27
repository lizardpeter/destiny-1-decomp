# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_knight_boss.es
#
# The Warpriest: the encounter of knight_boss_phase, in bundle 4175372950
# (fnv1("raid_epiphany_knight_boss")). All three plates held at once wake him. Then a
# round goes: his Hive in waves, a guardian for each plate whose death readies it, the
# glyphs read one after the other, the Brand for whoever read the last, and the Oculus,
# which breaks one of the three pillars. From the third round on the Taken come instead
# of the Hive.
#
# The Brand of the Initiate is the game's own effect: ten seconds, set back by a kill of
# its bearer's, five times over (the four other effects of the row have four, three, two
# and one). Used up it goes, and so does the time to hurt the Warpriest. Run out it kills
# its bearer, and somebody else of those in the arena has the next one.
#
# From the rows: the squads with their places and tasks, the plates, pillars and
# blights, which effects there are. From one run of the original (one run is an
# example): who comes when and how many, what is left of a wave when the next one comes,
# all the seconds, the devices' positions, that a broken sequence costs everybody's life
# the third time, and that the pillar goes on whose side of the arena the party stands,
# all open values. Ours, for that run did not get there: the fourth round (its squads as
# many as the third's), who of the arena is next to have the Brand, and what the end of
# enrage_timer does. Not written, for that run did without them: sq_psion, the turrets
# but two, and o_zoom_to_object.

@activity_bundle(0xF8DF2296)
objective obj_ultra_knight
objective obj_wave_1
objective obj_wave_2
objective obj_wave_3
objective obj_wave_4
objective obj_wave_trash
objective obj_wave_backfill
objective obj_glyph_guardian
objective obj_knight_guardian
objective obj_lurk_turret
squad sq_ultra_knight
squad_member sq_ultra_knight__boss
@member_counts([{wizard_1: 1, acolyte_3: 3}, {exploder_1: 1, thrall_2: 2}, {wizard_1: 1, acolyte_3: 3}])
static_array<squad, 3> sq_wave_1_anchors_1
@member_counts([{acolyte_major: 1, acolyte_3: 3}, {major_exploder_1: 1, thrall_2: 2}, {acolyte_major_1: 1, acolyte_3: 3}])
static_array<squad, 3> sq_wave_1_anchors_2
@member_counts([{acolyte_major_1: 1, acolyte_3: 3}, {major_exploder_1: 1, thrall_2: 2}, {acolyte_major_1: 1, acolyte_3: 3}])
static_array<squad, 3> sq_wave_2_anchors_1
@member_counts([{wizard_2: 2, acolyte_3: 3}, {major_exploder_1: 1, thrall_2: 2}, {wizard_2: 2, acolyte_3: 3}])
static_array<squad, 3> sq_wave_2_anchors_2
@member_counts([{0x14775E8E: 3, chimera_1: 1}, {0x14775E89: 4}, {0x14775E8E: 3, chimera_1: 1}])
static_array<squad, 3> sq_wave_3_anchors_1
@member_counts([{chimera_1: 1, 0x14775E89: 4}, {0xA585F197: 2, 0x14775E89: 4}, {chimera_1: 1, 0x14775E89: 4}])
static_array<squad, 3> sq_wave_3_anchors_2
@member_counts([{0x14775E89: 4}, {0x14775E89: 4}, {0x14775E89: 4}])
static_array<squad, 3> sq_wave_4_anchors_1
@member_counts([{chimera_2: 1}, {lurk_3: 4}, {chimera_2: 1}])
static_array<squad, 3> sq_wave_4_anchors_2
@member_counts([{acolyte_3: 3}, {thrall_2: 2}, {thrall_2_1: 2}, {thrall_2_2: 2}, {acolyte_3: 3}, {0x14775E8E: 3}, {0x14775E8E: 3}, {0x14775E8E: 3}])
static_array<squad, 8> sq_wave_trash
@member_counts([{acolyte_3: 3}, {acolyte_3: 3}, {lurk_3: 3}, {lurk_3: 3}])
static_array<squad, 4> sq_wave_backfill
static_array<squad, 6> sq_glyph_guardian
static_array<squad, 3> sq_knight_guardian
static_array<squad, 6> sq_lurk_turret
squad sq_visage
performance p_ultra_knight_intro
performance p_visage_machine
static_array<raid_epiphany_monolith, 3> monoliths
static_array<raid_epiphany_blight, 6> blight
raid_epiphany_taken_fx taken_fx
raid_epiphany_phylactery phylactery
object boss_spawner_object
object o_alpha_strike
sequence seq_roar
static_array<nav_point, 3> ap_wave
timer enrage_timer
trigger_volume kv_phylactery
trigger_group t_phylactery_kill_volume bind(kv_phylactery)
trigger_volume tv_boss_arena
player_trigger pt_boss_arena bind(tv_boss_arena)
player_monitor pm_boss_arena bind(tv_boss_arena)
trigger_volume tv_combatant_off_platform_left
trigger_volume tv_combatant_off_platform_right
safe_zone om_combatant_off_platform_left bind(tv_combatant_off_platform_left)
safe_zone om_combatant_off_platform_right bind(tv_combatant_off_platform_right)
object_filter of_combatant_off_platform_left
object_filter of_combatant_off_platform_right
object_filter of_invulnerable_filter
object_filter of_alpha_strike
object_filter of_alpha_strike_telegraph
object_filter of_drowned_in_blood
object_filter of_drowned_in_blood_bounce
object_filter of_drowned_in_blood_removal
object_filter of_drowned_in_blood_arena
hop_on ho_invulnerable
hop_on ho_alpha_strike
hop_on ho_alpha_strike_telegraph
hop_on ho_wipe
hop_on ho_drowned_in_blood_checker
hop_on ho_drowned_in_blood_removal
hop_on ho_drowned_in_blood
hop_on ho_drowned_in_blood_1
hop_on ho_drowned_in_blood_2
hop_on ho_drowned_in_blood_3
hop_on ho_drowned_in_blood_4
incident_listener feed
bool awake = false
bool fallen = false
bool time_is_up = false

@startup()
script ss_knight_boss():
    sq_ultra_knight.set_objective(obj_ultra_knight)
    say_objective([sq_wave_1_anchors_1, sq_wave_1_anchors_2], obj_wave_1)
    say_objective([sq_wave_2_anchors_1, sq_wave_2_anchors_2], obj_wave_2)
    say_objective([sq_wave_3_anchors_1, sq_wave_3_anchors_2], obj_wave_3)
    say_objective([sq_wave_4_anchors_1, sq_wave_4_anchors_2], obj_wave_4)
    say_objective([sq_wave_trash], obj_wave_trash)
    say_objective([sq_wave_backfill], obj_wave_backfill)
    say_objective([sq_glyph_guardian], obj_glyph_guardian)
    say_objective([sq_knight_guardian], obj_knight_guardian)
    say_objective([sq_lurk_turret], obj_lurk_turret)
    for squads in [sq_wave_1_anchors_1, sq_wave_1_anchors_2, sq_wave_2_anchors_1, sq_wave_2_anchors_2, sq_wave_trash]:
        for sq in squads:
            sq.activate_temperament("0x162A654A")
    for squads in [sq_wave_3_anchors_1, sq_wave_3_anchors_2, sq_wave_4_anchors_1, sq_wave_4_anchors_2]:
        for sq in squads:
            sq.activate_temperament("0x162A654A")
    of_invulnerable_filter.add(sq_ultra_knight)
    of_drowned_in_blood_removal.add_all_players()
    of_drowned_in_blood_arena.add_status("drowned_in_blood")
    taken_fx.raise()

def say_objective(groups, ours):
    for squads in groups:
        for sq in squads:
            sq.set_objective(ours)

def begin():
    phylactery.raise()
    t_phylactery_kill_volume.activate()
    for i in range(0, 3):
        monoliths[i].raise(i)
    pm_boss_arena.set_filter(of_drowned_in_blood_arena)
    ho_drowned_in_blood_checker.keep_all_players()
    p_ultra_knight_intro.start_performance("0x8C47E5D3", "0x9CD3EB24")
    sc_warpriest.wake()

def is_awake():
    return awake

def cleared():
    return fallen

script sc_warpriest():
    pt_boss_arena.reset()
    sleep(3)
    sleep_until(pt_boss_arena.is_triggered(), 0.5)
    for monolith in monoliths:
        monolith.call()
    sleep_until(monoliths[0].is_held() and monoliths[1].is_held() and monoliths[2].is_held(), 0.5)
    awake = true
    for monolith in monoliths:
        monolith.rest()
    boss_spawner_object.create()
    boss_spawner_object.set_device_position(1)
    enrage_timer.reset(625)                    # open value: from the one run; what its end does is ours
    enrage_timer.start()
    sq_ultra_knight__boss.set_control_flag(8, true)
    sleep(5)
    he_comes()
    round = 1
    while true:
        if round == 1:
            hive(sq_wave_1_anchors_1, sq_wave_1_anchors_2)
        elif round == 2:
            hive(sq_wave_2_anchors_1, sq_wave_2_anchors_2)
        elif round == 3:
            taken(sq_wave_3_anchors_1, sq_wave_3_anchors_2)
        else:
            taken(sq_wave_4_anchors_1, sq_wave_4_anchors_2)
        free_the_plates(round)
        if round <= 2:
            sc_backfill.restart()
        else:
            sc_taken_backfill.restart()
        carry_the_brand(read_the_glyphs())
        oculus()
        sleep(2)
        round = round + 1

# He comes out of his cloud, and nothing hurts him until he has.
def he_comes():
    sq_ultra_knight__boss.set_control_flag(16, false)
    ho_invulnerable.set_filter(of_invulnerable_filter)
    sq_ultra_knight.set_task(0)
    sq_ultra_knight.place()
    sq_ultra_knight__boss.place()              # (its flags went out before it was there, so it waits for its own)
    p_ultra_knight_intro.cue_performance("0xB6622307")
    p_visage_machine.cue_performance("0x2BFE9F0E", "0x2BA0A4BA")
    sc_fall.wake()
    sc_enrage.wake()
    sleep(2.5)
    ho_invulnerable.clear_filter()
    sq_ultra_knight__boss.set_control_flag(16, true)
    sc_ways.wake()

# --- The waves ---

def standing(groups):
    left = 0
    for squads in groups:
        for sq in squads:
            left = left + sq.alive_count()
    return left

# His Hive: three Knights for the plates and lesser ones about them, who are made up for every ten seconds; those of the round on top of
# them; and once few are left the other half of the round, and once fewer are left the plates' guardians.
def hive(first, second):
    here = [sq_wave_trash, sq_knight_guardian, first, second]
    lesser()
    knights()
    sleep(9.5)
    lesser()
    sleep(9.5)
    lesser()
    for i in range(0, 3):
        first[i].place()
    sleep(9.5)
    lesser()
    knights()
    sleep(8)
    sleep_until(standing(here) <= 10, 0.5)
    sleep(1)
    for i in range(0, 3):
        second[i].place()
    sleep(5)
    sleep_until(standing(here) <= 5, 0.5)
    seq_roar.start(ap_wave[2])
    for i in range(0, 3):
        sq_glyph_guardian[i].respawn()

def lesser():
    for i in range(0, 5):
        sq_wave_trash[i].respawn()

def knights():
    for sq in sq_knight_guardian:
        sq.respawn()

# The Taken: Oryx takes the place over, and they come out of blights, one side after the other, in two halves again.
def taken(first, second):
    here = [sq_wave_trash, first, second]
    p_visage_machine.start_performance("0x2BA0A4BA", "0x2BFE9F0E")
    sq_visage.place()
    taken_fx.rise()
    sleep(9.5)
    taken_fx.settle(0.5)
    half(first, 1, 0, 2, false)
    sleep_until(standing(here) <= 5, 0.5)
    half(second, 0, 2, 1, true)
    sleep_until(standing(here) <= 5, 0.5)
    seq_roar.stop()
    taken_fx.settle(0.3)
    for i in range(3, 6):
        blight[i].open()
    sleep(4)
    sq_glyph_guardian[3].set_task(9)
    sq_glyph_guardian[4].set_task(10)
    sq_glyph_guardian[5].set_task(12)
    for i in range(3, 6):
        sq_glyph_guardian[i].respawn()

# Side by side (0 left, 1 middle, 2 right), three seconds from one to the next, and with the last of them the lesser ones, again side by
# side. Each has its blight four seconds before it comes.
def half(anchors, one, two, three, with_turrets):
    blight[one].open()
    sleep(3)
    blight[two].open()
    sleep(1)
    out_of_a_blight(anchors[one])
    sleep(2)
    loose(anchors[one])
    blight[three].open()
    blight[0].open()
    sleep(1)
    out_of_a_blight(anchors[two])
    sleep(2)
    loose(anchors[two])
    blight[1].open()
    sleep(1)
    out_of_a_blight(anchors[three])
    out_of_a_blight(sq_wave_trash[5])
    sleep(2)
    loose(anchors[three])
    loose(sq_wave_trash[5])
    blight[2].open()
    sleep(1)
    out_of_a_blight(sq_wave_trash[6])
    if with_turrets:
        anchors[1].drop_squad(sq_lurk_turret[3])
    sleep(2)
    loose(sq_wave_trash[6])
    sleep(1)
    out_of_a_blight(sq_wave_trash[7])
    if with_turrets:
        anchors[1].drop_squad(sq_lurk_turret[2])
    sleep(2)
    loose(sq_wave_trash[7])

def out_of_a_blight(sq):
    sq.activate_temperament("temper_blight_spawn")
    sq.respawn()

def loose(sq):
    sq.deactivate_temperament("temper_blight_spawn")

# Where each of them goes: to his plate or his side first, and about it once he fights. Who came off the platform of his side fights down
# there. Left is the plate of monoliths[2], right the one of monoliths[0].
script sc_ways():
    of_combatant_off_platform_left.add(sq_knight_guardian[0])
    of_combatant_off_platform_left.add(sq_wave_1_anchors_1[0])
    of_combatant_off_platform_left.add(sq_wave_1_anchors_2[0])
    of_combatant_off_platform_left.add(sq_wave_2_anchors_1[0])
    of_combatant_off_platform_left.add(sq_wave_2_anchors_2[0])
    of_combatant_off_platform_left.add(sq_glyph_guardian[0])
    of_combatant_off_platform_right.add(sq_knight_guardian[2])
    of_combatant_off_platform_right.add(sq_wave_1_anchors_1[2])
    of_combatant_off_platform_right.add(sq_wave_1_anchors_2[2])
    of_combatant_off_platform_right.add(sq_wave_2_anchors_1[2])
    of_combatant_off_platform_right.add(sq_wave_2_anchors_2[2])
    of_combatant_off_platform_right.add(sq_glyph_guardian[2])
    om_combatant_off_platform_left.set_filter(of_combatant_off_platform_left)
    om_combatant_off_platform_right.set_filter(of_combatant_off_platform_right)
    for anchors in [sq_wave_1_anchors_1, sq_wave_2_anchors_1, sq_wave_3_anchors_1, sq_wave_4_anchors_1]:
        anchors[1].set_task(2)
    for anchors in [sq_wave_1_anchors_2, sq_wave_2_anchors_2, sq_wave_3_anchors_2, sq_wave_4_anchors_2]:
        anchors[1].set_task(7)
    for anchors in [sq_wave_3_anchors_1, sq_wave_4_anchors_1]:
        anchors[0].set_task(1)
        anchors[2].set_task(4)
    for anchors in [sq_wave_3_anchors_2, sq_wave_4_anchors_2]:
        anchors[0].set_task(6)
        anchors[2].set_task(9)
    sq_wave_trash[0].set_task(0)
    sq_wave_trash[2].set_task(4)
    sq_wave_trash[4].set_task(6)
    for i in range(5, 8):
        sq_wave_trash[i].set_task(i + 2)
    for i in range(2, 4):
        sq_lurk_turret[i].set_task(i)
    who = [sq_wave_trash[1], sq_wave_trash[3], sq_knight_guardian[1], sq_glyph_guardian[1], sq_knight_guardian[0], sq_glyph_guardian[0], sq_wave_1_anchors_1[0], sq_wave_2_anchors_1[0], sq_wave_1_anchors_2[0], sq_wave_2_anchors_2[0], sq_knight_guardian[2], sq_glyph_guardian[2], sq_wave_1_anchors_1[2], sq_wave_2_anchors_1[2], sq_wave_1_anchors_2[2], sq_wave_2_anchors_2[2]]
    first = [3, 5, 6, 6, 5, 5, 1, 1, 6, 6, 7, 7, 4, 4, 9, 9]
    fighting = [1, 2, 2, 2, 1, 1, 1, 1, 6, 6, 4, 4, 4, 4, 9, 9]
    now = [-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1]
    while true:
        for i in range(0, 16):
            way = first[i]
            if who[i].is_fighting():
                way = fighting[i]
            if i >= 4 and i < 10 and om_combatant_off_platform_left.any_objects_are_inside():
                way = 0
            if i >= 10 and om_combatant_off_platform_right.any_objects_are_inside():
                way = 0
            if way != now[i]:
                who[i].set_task(way)
                now[i] = way
        sleep(0.5)

# Three on either side while the glyphs are read and he can be hurt: what the Brand's bearer lives on.
script sc_backfill():
    sleep(3)
    sq_wave_backfill[0].set_task(2)
    sq_wave_backfill[1].set_task(1)
    while true:
        sq_wave_backfill[0].respawn()
        sq_wave_backfill[1].respawn()
        sleep(5)

script sc_taken_backfill():
    sleep(3)
    sq_wave_backfill[2].set_task(1)
    sq_wave_backfill[3].set_task(2)
    blight[0].open()
    sleep(3)
    blight[2].open()
    sleep(1)
    sq_wave_backfill[2].respawn()
    sleep(3)
    sq_wave_backfill[3].respawn()
    while true:
        sleep(0.5)
        for i in range(0, 2):
            if sq_wave_backfill[2 + i].alive_count() <= 1:
                blight[2 * i].open()
                sleep(4)
                sq_wave_backfill[2 + i].respawn()

# --- The glyphs ---

# Each plate is ready once its guardian is dead.
def free_the_plates(round):
    guard = 0
    if round > 2:
        guard = 3
    ready = [false, false, false]
    while not (ready[0] and ready[1] and ready[2]):
        sleep(0.5)
        for i in range(0, 3):
            if not ready[i] and sq_glyph_guardian[guard + i].alive_count() == 0:
                ready[i] = true
                monoliths[2 - i].ready()
    sleep(0.5)

# One plate after the other, in an order nobody knows. It is broken when somebody leaves a plate that was read, or stands on one whose
# turn it is not. The answer is the plate that was read last.
def read_the_glyphs():
    order = shuffled()
    broken = 0
    at = 0
    kept = [false, false, false]
    feed.announce("0x7792E632")                # "Glyph sequence started"
    for monolith in monoliths:
        monolith.watch()
    monoliths[order[0]].light()
    while at < 3:
        sleep(0.1)
        lost = false
        for i in range(0, 3):
            if i < at:
                if monoliths[order[i]].is_held():
                    kept[i] = true
                elif kept[i]:
                    lost = true
            elif i > at and monoliths[order[i]].stepped_on():
                lost = true
        if lost:
            broken = broken + 1
            feed.announce("0xBE1D23F8")        # "Glyph released - sequence broken"
            if broken < 3:
                sleep(1)
            for monolith in monoliths:
                monolith.reject(broken == 3)
            sleep(3)
            for monolith in monoliths:
                monolith.forgive()
            if broken == 3:
                sleep(2)
                broken = 0
                for monolith in monoliths:
                    monolith.spare()
            at = 0
            kept = [false, false, false]
            for monolith in monoliths:
                monolith.watch()
            monoliths[order[0]].light()
        elif monoliths[order[at]].stepped_on():
            monoliths[order[at]].read()
            at = at + 1
            if at < 3:
                monoliths[order[at]].light()
    sleep(0.5)
    for monolith in monoliths:
        monolith.rest()
    return order[2]

def shuffled():
    order = [0, 1, 2]
    for i in range(0, 2):
        j = mathlib.random_int_inclusive(i, 2)
        kept = order[i]
        order[i] = order[j]
        order[j] = kept
    return order

# --- The Brand ---

# From whoever read the last plate, until it is used up, or until his time is up, or until nobody is left to have it. Does the client not
# say who read it, everybody has it who stands there.
def carry_the_brand(plate):
    brands = [ho_drowned_in_blood, ho_drowned_in_blood_4, ho_drowned_in_blood_3, ho_drowned_in_blood_2, ho_drowned_in_blood_1]
    given = 0
    bearer = monoliths[plate].by_whom()
    time_is_up = false
    sc_time.restart()
    while bearer != "" and not time_is_up:
        if bearer == "?":
            brands[given].set_volume(monoliths[plate].tv_glyph)
        elif given == 0:
            of_drowned_in_blood.clear()
            of_drowned_in_blood.add_player(bearer)
            brands[given].set_filter(of_drowned_in_blood)
        else:
            of_drowned_in_blood_bounce.clear()
            of_drowned_in_blood_bounce.add_player(bearer)
            brands[given].set_filter(of_drowned_in_blood_bounce)
        sleep_until_timeout(pm_boss_arena.test_any_inside(), 5)
        sleep_until(time_is_up or not pm_boss_arena.test_any_inside(), 0.5)
        if not time_is_up:
            sleep_until_timeout(pm_boss_arena.is_down(bearer), 2)
            brands[given].clear_filter()
            given = given + 1
            if given < 5 and pm_boss_arena.is_down(bearer):
                bearer = another()
            else:
                bearer = ""
    sc_time.kill()

script sc_time():
    sleep(44)
    time_is_up = true

# Whoever of those in the arena answers first.
def another():
    pt_boss_arena.reset()
    sleep_until_timeout(pt_boss_arena.tripped_by() != "", 3)
    if pt_boss_arena.tripped_by() == "?":
        return ""
    return pt_boss_arena.tripped_by()

# --- The Oculus ---

# It looks at everybody who is not behind a pillar. Then the pillar goes on whose side the most of the party are, and who is left of the
# Hive is gone.
def oculus():
    sq_ultra_knight__boss.activate_temperament("0x25C97CFC")
    sleep(1)
    for seen in [of_alpha_strike, of_alpha_strike_telegraph]:
        seen.clear()
        seen.add_all_players()
        for monolith in monoliths:
            if monolith.monolith.is_standing():
                seen.leave_out(monolith.tv_monolith)
    sc_backfill.kill()
    sc_taken_backfill.kill()
    for sq in sq_wave_backfill:
        sq.set_task(0)
    sleep(0.5)
    feed.announce("0x2A4DF4AF")                # "The Warpriest calls upon the Oculus"
    for monolith in monoliths:
        monolith.monolith.bear()
    o_alpha_strike.create()
    phylactery.open()
    take_the_brand()
    sleep(3)
    ho_alpha_strike.set_filter(of_alpha_strike)
    ho_alpha_strike_telegraph.set_filter(of_alpha_strike_telegraph)
    sleep(1.5)
    disperse()
    sleep(3.5)
    ho_alpha_strike.clear_filter()
    ho_alpha_strike_telegraph.clear_filter()
    o_alpha_strike.delete_object()
    phylactery.shut()
    for monolith in monoliths:
        monolith.monolith.rest()
    sc_break.restart()

def take_the_brand():
    for brand in [ho_drowned_in_blood, ho_drowned_in_blood_1, ho_drowned_in_blood_2, ho_drowned_in_blood_3, ho_drowned_in_blood_4]:
        brand.clear_filter()
    ho_drowned_in_blood_removal.set_filter(of_drowned_in_blood_removal)
    sc_removed.restart()

script sc_removed():
    sleep(9)                                   # (it is on them once; off again before the next Brand)
    ho_drowned_in_blood_removal.clear_filter()

def disperse():
    for squads in [sq_wave_trash, sq_wave_backfill, sq_knight_guardian, sq_glyph_guardian, sq_lurk_turret, sq_wave_1_anchors_1, sq_wave_1_anchors_2, sq_wave_2_anchors_1, sq_wave_2_anchors_2, sq_wave_3_anchors_1, sq_wave_3_anchors_2, sq_wave_4_anchors_1, sq_wave_4_anchors_2]:
        for sq in squads:
            if sq.alive_count() > 0:
                sq.kill()
    if sq_visage.alive_count() > 0:
        sq_visage.kill()

script sc_break():
    sleep(1)
    most = -1
    which = -1
    for i in range(0, 3):
        if monoliths[i].monolith.is_standing() and monoliths[i].party() > most:
            which = i
            most = monoliths[i].party()
    if which >= 0:
        monoliths[which].monolith.shatter()
    sleep(3)
    sq_ultra_knight__boss.deactivate_temperament("0x25C97CFC")

# --- The end ---

script sc_enrage():
    sleep_until(enrage_timer.is_expired())
    ho_wipe.keep_all_players()
    sleep(5)                                   # open value
    ho_wipe.clear_filter()

script sc_fall():
    sleep_until(not sq_ultra_knight__boss.is_alive(), 0.25)
    for part in [sc_warpriest, sc_enrage, sc_ways, sc_backfill, sc_taken_backfill, sc_time, sc_break, sc_removed]:
        part.kill()
    t_phylactery_kill_volume.deactivate()
    for monolith in monoliths:
        monolith.rest()
        monolith.monolith.rest()
    for effect in [ho_drowned_in_blood, ho_drowned_in_blood_1, ho_drowned_in_blood_2, ho_drowned_in_blood_3, ho_drowned_in_blood_4]:
        effect.clear_filter()
    for effect in [ho_drowned_in_blood_removal, ho_alpha_strike, ho_alpha_strike_telegraph, ho_wipe]:
        effect.clear_filter()
    o_alpha_strike.delete_object()
    phylactery.shut()
    taken_fx.settle(0)
    seq_roar.stop()
    disperse()
    fallen = true
    sleep(0.5)
    ho_drowned_in_blood_checker.clear_filter()
