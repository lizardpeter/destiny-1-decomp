# Crota's End, Ir Yut the Deathsinger. Ours, instead of D1 Reimagined's raid1_lens_council, which wants the left hall
# entered before the right one, and both cleared, before it brings her.
#
# From the packages and the game: she stands in the room above the way in, a Shrieker at each side of her; a hall on the
# left and one on the right lead up to it from the square, each with squads of its own. So: the square, its two sides,
# the halls whenever somebody enters them, and she with her guard once the sides are cleared or somebody is on his way
# up. She is what ends it.
#
# Stand-ins, not Bungie's: the order of the waves in the square. Not here: her song's end (the Liturgy of Ruin, which
# kills the party when she is left to sing).
@activity_bundle("raid1_lens_council")
objective obj_intro
objective obj_top_cleavers
objective obj_left_side
objective obj_right_side
objective obj_left_hall
objective obj_right_hall
objective obj_boss_room
squad sq_kneeling_knight_1
squad sq_kneeling_knight_2
static_array<squad, 3> sq_intro_acolytes
squad sq_intro_knight_1
squad sq_intro_knight_2
static_array<squad, 3> sq_intro_knight_right
static_array<squad, 3> sq_intro_knight_left
squad sq_intro_boomer_1
squad sq_intro_boomer_2
squad sq_top_cleaver_left
squad sq_top_cleaver_right
squad sq_left_wizard
squad sq_left_acolytes_1
squad sq_left_acolytes_2
squad sq_left_acolytes
squad sq_left_cleaver_1
squad sq_left_cleaver_2
squad sq_right_wizard
squad sq_right_acolytes_1
squad sq_right_acolytes_2
squad sq_right_acolytes
squad sq_right_cleaver_1
squad sq_right_cleaver_2
squad sq_thrall_left_1
squad sq_thrall_left_2
squad sq_thrall_left_3
squad sq_thrall_right_1
squad sq_thrall_right_2
squad sq_thrall_right_3
squad sq_left_hall_acolytes_1
squad sq_left_hall_acolytes_2
squad sq_left_hall_knight
squad sq_left_hall_cleaver_1
squad sq_left_hall_cleaver_2
squad sq_right_hall_acolytes_1
squad sq_right_hall_acolytes_2
squad sq_right_hall_knight
squad sq_right_hall_cleaver_1
squad sq_right_hall_cleaver_2
squad sq_boss
squad sq_boss_knight_1
squad sq_boss_knight_2
squad sq_turret_left
squad sq_turret_right
static_array<squad, 3> sq_ogres
static_array<squad, 3> sq_ogre_acolytes
trigger_volume tv_start_encounter
player_trigger pt_start_encounter bind(tv_start_encounter)
trigger_volume tv_left_hall
player_trigger pt_left_hall bind(tv_left_hall)
trigger_volume tv_right_hall
player_trigger pt_right_hall bind(tv_right_hall)
bool sides_cleared = false
bool on_the_way_up = false
bool she_is_there = false
bool she_fell = false

def deathsinger_fights():
    return she_is_there

def deathsinger_fell():
    return she_fell

def bring(squads, objective_row):
    for sq in squads:
        sq.set_objective(objective_row)
        sq.place()

def all_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

def begin():
    sc_square.wake()
    sc_left_hall.wake()
    sc_right_hall.wake()
    sc_deathsinger.wake()

script sc_square():
    sleep_until(pt_start_encounter.is_triggered())
    first = [sq_kneeling_knight_1, sq_kneeling_knight_2, sq_intro_knight_1, sq_intro_knight_2, sq_intro_boomer_1, sq_intro_boomer_2, sq_intro_acolytes[0], sq_intro_acolytes[1], sq_intro_acolytes[2], sq_intro_knight_right[0], sq_intro_knight_right[1], sq_intro_knight_right[2], sq_intro_knight_left[0], sq_intro_knight_left[1], sq_intro_knight_left[2]]
    bring(first, obj_intro)
    sleep_until(all_dead(first))
    bring([sq_top_cleaver_left, sq_top_cleaver_right], obj_top_cleavers)
    left = [sq_left_wizard, sq_left_acolytes_1, sq_left_acolytes_2, sq_left_acolytes, sq_left_cleaver_1, sq_left_cleaver_2, sq_thrall_left_1, sq_thrall_left_2, sq_thrall_left_3]
    right = [sq_right_wizard, sq_right_acolytes_1, sq_right_acolytes_2, sq_right_acolytes, sq_right_cleaver_1, sq_right_cleaver_2, sq_thrall_right_1, sq_thrall_right_2, sq_thrall_right_3]
    sleep_until(all_dead([sq_top_cleaver_left, sq_top_cleaver_right]))
    bring(left, obj_left_side)
    bring(right, obj_right_side)
    sleep_until(all_dead(left) and all_dead(right))
    sides_cleared = true

script sc_left_hall():
    sleep_until(pt_left_hall.is_triggered())
    on_the_way_up = true
    bring([sq_left_hall_acolytes_1, sq_left_hall_acolytes_2, sq_left_hall_knight, sq_left_hall_cleaver_1, sq_left_hall_cleaver_2], obj_left_hall)

script sc_right_hall():
    sleep_until(pt_right_hall.is_triggered())
    on_the_way_up = true
    bring([sq_right_hall_acolytes_1, sq_right_hall_acolytes_2, sq_right_hall_knight, sq_right_hall_cleaver_1, sq_right_hall_cleaver_2], obj_right_hall)

script sc_deathsinger():
    sleep_until(sides_cleared or on_the_way_up)
    she_is_there = true
    bring([sq_boss, sq_boss_knight_1, sq_boss_knight_2, sq_turret_left, sq_turret_right], obj_boss_room)
    bring(sq_ogres, obj_boss_room)
    bring(sq_ogre_acolytes, obj_boss_room)
    # dead, and not merely not there yet
    sleep_until(sq_boss.was_reported_alive() and sq_boss.alive_count() == 0)
    she_fell = true
