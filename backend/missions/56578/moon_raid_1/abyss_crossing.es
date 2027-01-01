# Crota's End, the Abyss: the way through the dark and the bridge at its end. Ours, instead of D1 Reimagined's
# raid1_abyss_maze, which cannot be finished: it wants every Thrall of the maze dead, and then somebody on the bridge
# (tv_bridge lies 90 m out over the drop) before it raises the plate that builds it.
#
# From the packages: where the volumes and spawn points are. The maze is north of the plate, three levels; the plate and
# the ground it is on (tv_sigil, tv_valid_finale_area) are at its end, with the finale's Knights, Wizards and Ogres
# around them; the bridge goes on from there to the door (tv_finale_finished). So: the maze, the plate, the fight for it
# while the bridge grows, the bridge, whoever waits behind it.
#
# Stand-ins, not Bungie's: every time and number below, that the maze's Thrall keep coming, and that the bridge only
# grows while somebody is on that ground (players tell it so). The numbers: a squad of the maze has a cell of Thrall and
# one of Cursed Thrall, and 20 to 41 places to come from, so it is meant to be many.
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
squad sq_ogres
squad sq_ogre_farside
static_array<squad, 2> sq_knights
squad sq_knights_finale
static_array<squad, 2> sq_final_wizards
static_array<object, 7> o_chest
static_array<object, 7> o_chest_device_controller
object o_door_device_controller
object o_darkness_snare_protection
static_array<object, 6> o_darkness_snare_protection_bridge
moon_raid_1_abyss_sigil finale_sigil
trigger_volume tv_bridge
player_monitor pm_bridge bind(tv_bridge)
trigger_volume tv_finale_finished
player_trigger pt_finale_finished bind(tv_finale_finished)
sequence au_hive_wave_announce
encounter_handle moon_raid_1_audio
player_trigger pt_grid_level_1
player_trigger pt_grid_level_2
player_trigger pt_grid_level_3
static_array<player_trigger, 6> pt_thrall_trigger
int thrall_away_seconds = 12
int segment_seconds = 9
bool at_the_plate = false
bool bridge_stands = false
bool crossed = false

def cleared():
    return crossed

def begin():
    # the last bridge's pieces are there from the start, without power: nobody sees them (as in the capture)
    for segment in finale_sigil.specops_abyss_bridge.o_bridge_segment:
        segment.create()
        segment.set_device_power(0)
    moon_raid_1_audio.abyss()
    au_hive_wave_announce.start()
    o_darkness_snare_protection.create()
    for i in range(0, 7):
        o_chest_device_controller[i].create()
        o_chest[i].create()
    for sq in sq_thrall_triggered:
        sq.set_objective(obj_grid)
        sq.set_member_counts([3])
    sc_ambushes.wake()
    sc_maze.wake()
    sc_plate.wake()
    sc_far_side.wake()

# Six places in the maze where more Thrall jump out, in whatever order the party comes by.
script sc_ambushes():
    sent = []
    for i in range(0, 6):
        sent[i] = false
    while not at_the_plate:
        for i in range(0, 6):
            if not sent[i] and pt_thrall_trigger[i].is_triggered():
                sent[i] = true
                sq_thrall_triggered[i].place()
        sleep(0.5)

# The maze's own four squads, from level to level, back a while after they are dead until the party is at the plate.
script sc_maze():
    for sq in sq_thrall:
        sq.set_objective(obj_grid)
        sq.set_member_counts([5, 1])
    for sq in sq_shrieker:
        sq.place()
    sleep_until(pt_grid_level_1.is_triggered())
    sq_thrall[0].place()
    sq_thrall[1].place()
    sleep_until(pt_grid_level_2.is_triggered() or at_the_plate)
    sq_thrall[2].place()
    sleep_until(pt_grid_level_3.is_triggered() or at_the_plate)
    sq_thrall[3].place()
    while not at_the_plate:
        for sq in sq_thrall:
            if sq.held_down(thrall_away_seconds):
                sq.respawn()
        sleep(1)

# The plate: the bridge grows a piece at a time while somebody holds the ground around it, and carries once it is whole. In the one
# run of the original that was captured the pieces got their power 8.6 s apart, and all of them went to position 1 together.
script sc_plate():
    finale_sigil.raise()
    sleep_until(finale_sigil.stood_on())
    at_the_plate = true
    moon_raid_1_audio.abyss_plate()
    au_hive_wave_announce.start()
    for sq in [sq_knights_finale, sq_shrieker_finale, sq_ogres]:
        sq.set_objective(obj_finale)
        sq.place()
    for sq in sq_final_wizards:
        sq.place()
    for segment in finale_sigil.specops_abyss_bridge.o_bridge_segment:
        sleep(segment_seconds)
        sleep_until(finale_sigil.specops_abyss_bridge.party_in_place())
        segment.set_device_power(1)
    # until its device is at 1 a piece is light without a floor
    for segment in finale_sigil.specops_abyss_bridge.o_bridge_segment:
        segment.set_device_position(1)
    moon_raid_1_audio.abyss_bridge()
    for lamp in o_darkness_snare_protection_bridge:
        lamp.create()
    o_door_device_controller.create()
    bridge_stands = true

# Over the bridge.
script sc_far_side():
    sleep_until(bridge_stands and pm_bridge.test_any_inside())
    for sq in [sq_thrall_bridge, sq_thrall_bridge_farside]:
        sq.set_member_counts([4, 1])
        sq.place()
    sq_ogre_farside.place()
    for sq in sq_knights:
        sq.set_objective(obj_knights)
        sq.place()
    # the gate behind the bridge
    o_door_device_controller.set_device_position(1)
    sleep_until(pt_finale_finished.is_triggered())
    crossed = true
