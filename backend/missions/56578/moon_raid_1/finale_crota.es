# Crota's End, the last hall, beside D1 Reimagined's raid1_lens_finale. Ours: the Swordbearer who comes back, Crota's
# death by itself, and the stations of the squads whose names do not say them.
#
# Their script places the Swordbearer (sq_knights_red_center) once. The sword he drops is the only one there is, it
# lasts for less than a minute, and Crota takes more than one, so somebody has to bring another. Seen in the game: this
# squad's Knight has the name Swordbearer and drops the relic, both without a word from the host.
@activity_bundle("raid1_lens_finale")
squad sq_ultra_knight
squad sq_knights_red_center
squad sq_knights_cleaver_left
squad sq_knights_cleaver_right
squad sq_acolytes_center
objective obj_ultra_knight
objective obj_initial_assault
# Not in the rows: how long he stays away. A stand-in, not Bungie's value.
int swordbearer_away_seconds = 60
int sword_seconds = 38  # how long a sword lasts, D1 Reimagined's number
encounter_handle moon_raid_1_audio

# Dead, and not merely not there yet: a squad nobody has placed has nobody alive either.
def fell(sq):
    return sq.was_reported_alive() and sq.alive_count() == 0

# The objectives' tasks by their names (all 31 in this hall are known) and where their areas are. Crota's is the middle of
# his platform; position_1 and position_2, the windows to its right and left, are where he goes later, and what sends
# him is not known. The red knight's `_engaged` one is the whole lower floor, up to the door.
def station(sq, objective_row, task):
    sq.set_objective(objective_row)
    sq.set_task(task)

def begin():
    station(sq_ultra_knight, obj_ultra_knight, "center_stage_initial")
    station(sq_knights_red_center, obj_initial_assault, "red_knight_engaged")
    station(sq_knights_cleaver_left, obj_initial_assault, "left_knights")
    station(sq_knights_cleaver_right, obj_initial_assault, "right_knights")
    station(sq_acolytes_center, obj_initial_assault, "center_fallback")
    sc_swordbearer.wake()
    sc_music.wake()

def crota_fell():
    return fell(sq_ultra_knight)

# The music: Crota rises; the sword is out for a while once its bearer is dead.
script sc_music():
    sleep_until(sq_ultra_knight.was_reported_alive())
    moon_raid_1_audio.crota()
    while not crota_fell():
        sleep_until(fell(sq_knights_red_center) or crota_fell())
        if not crota_fell():
            moon_raid_1_audio.sword_is_out()
            sleep_until_timeout(crota_fell(), sword_seconds)
            moon_raid_1_audio.sword_is_gone()
            sleep_until(not fell(sq_knights_red_center) or crota_fell())
    moon_raid_1_audio.crota_fell()

script sc_swordbearer():
    while true:
        sleep_until(crota_fell() or sq_knights_red_center.held_down(swordbearer_away_seconds))
        if crota_fell():
            return
        sq_knights_red_center.respawn()
