# A Guardian Rises, the Breach: the Fallen come in waves, and the garage door opens after the last
# fight. Ours. It has the name of D1 Reimagined's file for this group, so the loader takes it instead
# of theirs, which places its 16 squads at once when the phase begins.
#
# Which trigger brings which squads: the table in D1 Reimagined's notes (third_party,
# notes/ps4-56578-breach-sequences-2026-10-31.md, "The Breach by name"), read from Blam Network's
# reconstruction of the encounter, so not evidence by itself. Two things bear it out:
# - it names the 16 squads, in the order, that one capture of a live host shows change (their README);
# - in the packages each trigger's volume lies on the way in that order, and each wave's spawn points
#   lie ahead of the volume (docs/mission-scripts.md, "The Breach's waves").
# The other 14 squads never changed in that capture and nothing places them here, though
# pt_fallen_b_spawn has squads of its name (floor_b, wall_r_b, wall_l_b).
#
# Every wave waits for its own trigger only: one the player misses costs its wave and holds up nothing.
# They start with the mission rather than with the phase, whose objectives take up to a minute to
# announce while the player walks on.
@activity_bundle(0xfc0e45a3)
squad sq_fallen_first_vandal
squad sq_fallen_bouncedown_c
squad sq_fallen_wall_l_c
squad sq_fallen_dropdown_e
squad sq_fallen_1c
squad sq_fallen_2
squad sq_fallen_dropdown_f
squad sq_fallen_floor_f
squad sq_fallen_wall_r_f
squad sq_fallen_dropdown_g
squad sq_fallen_wall_l_g
squad sq_fallen_h
squad sq_fallen_garage_vandals_2
squad sq_fallen_garage_vandals_3
squad sq_fallen_garage_melee
squad sq_fallen_garage_exit
# who comes in by an entrance of its own
squad_member sq_fallen_bouncedown_c__vandal_blade
squad_member sq_fallen_wall_l_c__dreg
squad_member sq_fallen_dropdown_e__dreg
squad_member sq_fallen_1c__dreg
squad_member sq_fallen_2__dreg_a
squad_member sq_fallen_2__dreg_b
squad_member sq_fallen_dropdown_f__dreg
squad_member sq_fallen_dropdown_f__dreg1
squad_member sq_fallen_floor_f__dreg
squad_member sq_fallen_wall_r_f__dreg
squad_member sq_fallen_dropdown_g__dreg
squad_member sq_fallen_wall_l_g__dreg
squad_member sq_fallen_garage_vandals_2__vandal_2
squad_member sq_fallen_garage_vandals_3__vandal_3
squad_member sq_fallen_garage_melee__dreg1
squad_member sq_fallen_garage_melee__dreg2
squad_member sq_fallen_garage_melee__dreg3
player_trigger pt_fallen_1b_spawn
player_trigger pt_fallen_c_spawn
player_trigger pt_fallen_melee
player_trigger pt_fallen_arena_spawn
player_trigger pt_corr_spawn_b
player_trigger pt_corr_spawn_b_melee
player_trigger pt_corr_spawn_b_rear
player_trigger pt_fallen_vandal_spawn
player_trigger pt_fallen_3_spawn
player_trigger pt_exit
object o_breach_cables
object o_breach_doors_exit
encounter_handle bundle_3c2f5ed5

# D1 Reimagined's phase script calls this. The waves are already waiting.
def begin_breach(): pass

# Nor this: the chest is there from the start (breach_chest.es).
def arm_chest(): pass

# Somebody has been in the Breach: their scripts for the phases before it ask.
def entered():
    return sq_fallen_first_vandal.area_entered()

# The Ghost's line after the first of them: the moment is D1 Reimagined's reading of a recording.
@startup()
script sc_line_first_vandal():
    sleep_until(sq_fallen_first_vandal.was_reported_alive())
    sleep_until(sq_fallen_first_vandal.alive_count() == 0)
    sleep(3)
    bundle_3c2f5ed5.seq_d_o3_10.cue_start()

# The entrances. Which member has which is the same table's; the actions were seen to play in this build under D1
# Reimagined's host (the notes above, "Entrances"). A member with orders is placed by its own row, with its squad.
command_script cs_drop():
    scripted_sequence("fallen_drop")

command_script cs_vandal_drop():
    scripted_sequence("act_fallen_intro_vandal_drop")

command_script cs_vault_left():
    scripted_sequence("act_fallen_vault_left")

command_script cs_vault_right():
    scripted_sequence("act_fallen_vault_right")

command_script cs_grate_climb():
    scripted_sequence("act_fallen_intro_grate_climb")

def wave(trigger, squads):
    sleep_until(trigger.is_triggered())
    for sq in squads:
        sq.place()

# The corridor
@startup()
script sc_wave_1b():
    wave(pt_fallen_1b_spawn, [sq_fallen_first_vandal])

@startup()
script sc_wave_c():
    wave(pt_fallen_c_spawn, [sq_fallen_bouncedown_c, sq_fallen_wall_l_c])
    sq_fallen_bouncedown_c__vandal_blade.execute(cs_vandal_drop())
    sq_fallen_wall_l_c__dreg.execute(cs_vault_right())

@startup()
script sc_wave_melee():
    wave(pt_fallen_melee, [sq_fallen_dropdown_e])
    sq_fallen_dropdown_e__dreg.execute(cs_drop())

# The container hall
@startup()
script sc_wave_arena():
    wave(pt_fallen_arena_spawn, [sq_fallen_1c, sq_fallen_2])
    sq_fallen_1c__dreg.execute(cs_drop())
    sq_fallen_2__dreg_a.execute(cs_drop())
    sq_fallen_2__dreg_b.execute(cs_drop())

# The mines
@startup()
script sc_wave_mines():
    wave(pt_corr_spawn_b, [sq_fallen_dropdown_f])
    sq_fallen_dropdown_f__dreg.execute(cs_drop())
    sq_fallen_dropdown_f__dreg1.execute(cs_drop())

@startup()
script sc_wave_mines_melee():
    wave(pt_corr_spawn_b_melee, [sq_fallen_floor_f, sq_fallen_wall_r_f])
    sq_fallen_floor_f__dreg.execute(cs_grate_climb())
    sq_fallen_wall_r_f__dreg.execute(cs_vault_left())

@startup()
script sc_wave_mines_rear():
    wave(pt_corr_spawn_b_rear, [sq_fallen_dropdown_g, sq_fallen_wall_l_g, sq_fallen_h])
    sq_fallen_dropdown_g__dreg.execute(cs_drop())
    sq_fallen_wall_l_g__dreg.execute(cs_vault_right())

# The garage: five Fallen, then three more from beyond the door once one of the five is left, or the
# player is at the exit (the same table).
def garage_left():
    return sq_fallen_garage_vandals_2.alive_count() + sq_fallen_garage_vandals_3.alive_count() + sq_fallen_garage_melee.alive_count()

@startup()
script sc_garage():
    # the first trigger is the table's; the two behind it are for a player who missed it
    sleep_until(pt_fallen_vandal_spawn.is_triggered() or pt_fallen_3_spawn.is_triggered() or pt_exit.is_triggered())
    for sq in [sq_fallen_garage_vandals_2, sq_fallen_garage_vandals_3, sq_fallen_garage_melee]:
        sq.place()
    sq_fallen_garage_vandals_2__vandal_2.execute(cs_vandal_drop())
    sq_fallen_garage_vandals_3__vandal_3.execute(cs_vandal_drop())
    sq_fallen_garage_melee__dreg1.execute(cs_drop())
    sq_fallen_garage_melee__dreg2.execute(cs_drop())
    sq_fallen_garage_melee__dreg3.execute(cs_drop())
    # The way on is shut until this script opens it, so neither wait may last for ever: a Fallen out
    # of reach, or a squad the client never makes, must not shut the player in. Open values: both times.
    if not sleep_until_timeout(garage_left() <= 1 or pt_exit.is_triggered(), 300):
        print("the garage fight is not over after 300 s: the door opens all the same")
    sleep_until_timeout(pt_fallen_3_spawn.is_triggered() or pt_exit.is_triggered(), 30)
    sq_fallen_garage_exit.place()
    open_garage_door()

# Two objects, moved together as in D1 Reimagined's run that first got through (route10,
# notes/ps4-56578-continuation-2026-10-27.md); neither row is touched before, and the door is shut then.
# - o_breach_cables (prop 3): in their later runs moving this one alone opened the way. The packages do
#   not say why: it is a hanging cable in the container hall, 180 m from the door.
# - o_breach_doors_exit (prop 2): by its name, its model (that of o_breach_doors_lights, which opens the
#   Breach's grey barrier) and its place, the garage's exit door; in route10 it was not enough by itself.
# That the door opens when the last wave comes is inferred: that wave's spawn points are behind it.
def open_garage_door():
    for o in [o_breach_cables, o_breach_doors_exit]:
        o.create()
        o.set_device_position(1)
