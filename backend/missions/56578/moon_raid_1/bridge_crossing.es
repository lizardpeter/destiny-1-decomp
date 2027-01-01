# Crota's End, the Bridge. Ours, instead of D1 Reimagined's raid1_lens_bridge, which cannot be finished: it raises the
# plate that builds the bridge only after four rounds at the crystals, two of which stand on the far side of the drop.
#
# From the packages: the near side has the plate (specops_lens_sigil) with a totem on its left and one on its right
# (crystal and sentinel 1 and 2), the far side the same (3 and 4); the bridge's seven pieces lie between the plates; the
# red Knight and the near squads come into being behind the near plate, the blue Knights and everyone else behind the far
# one. In Crota's hall the red Knight of the same kind of name is the Swordbearer. How it goes, as players tell it: hold
# the plate until the bridge stands, take the Swordbearer's sword over it, kill the Gatekeeper there with it, and in the
# end two of them. The blue Knights are taken to be the Gatekeepers.
#
# Stand-ins, not Bungie's: every time below, and that the bridge stays once it stands (players tell that it goes when the
# plate is left; one alone could never cross it then). Not here: the totems' killing of everybody while nobody stands at
# them (ho_wipe).
@activity_bundle("raid1_lens_bridge")
objective obj_nearside
objective obj_farside
objective obj_finale
squad sq_red_knight
static_array<squad, 4> sq_blue_knight
squad sq_cliff_thrall
squad sq_cliff_thrall_upper
squad sq_cliff_thrall_lower
static_array<squad, 2> sq_near_lower_aco
static_array<squad, 2> sq_near_lower_thrall
squad sq_near_lower_exploder
static_array<squad, 2> sq_near_upper_aco
static_array<squad, 2> sq_near_upper_thrall
squad sq_near_upper_exploder
static_array<squad, 2> sq_near_mid_thrall
static_array<squad, 2> sq_far_left_aco
static_array<squad, 2> sq_far_left_thrall
squad sq_far_left_wizard
static_array<squad, 2> sq_far_right_aco
static_array<squad, 2> sq_far_right_thrall
squad sq_far_right_wizard
static_array<squad, 2> sq_far_mid_thrall
squad sq_far_mid_wizard
squad sq_boss_left
squad sq_boss_right
static_array<squad, 6> sq_final_blue_knight
static_array<squad, 6> sq_final_thrall
static_array<squad, 6> sq_final_normal_knight
object no_crystal1_hill
object no_crystal2_hill
object no_crystal3_hill
object no_crystal4_hill
moon_raid_1_sentinel specops_bridge_sentinel_1
moon_raid_1_sentinel specops_bridge_sentinel_2
moon_raid_1_sentinel specops_bridge_sentinel_3
moon_raid_1_sentinel specops_bridge_sentinel_4
moon_raid_1_lens_sigil specops_lens_sigil
moon_raid_1_lens_sigil_far specops_lens_sigil_far
moon_raid_1_lens_bridge_segments specops_lens_bridge
trigger_volume tv_start_hill
player_monitor pm_start_hill bind(tv_start_hill)
trigger_volume tv_bridge_crossed
player_monitor pm_bridge_crossed bind(tv_bridge_crossed)
trigger_volume tv_near_side
player_monitor pm_near_side bind(tv_near_side)
trigger_volume tv_far_side_hop_on
trigger_group to_far_side_hop_on bind(tv_far_side_hop_on)
trigger_volume tv_complete
player_trigger pt_complete bind(tv_complete)
int segment_seconds = 6
int near_away_seconds = 25
int swordbearer_away_seconds = 45
bool somebody_is_over = false
bool gatekeepers_fell = false
bool crossed = false

def pieces():
    return [specops_lens_bridge.o_bridge0, specops_lens_bridge.o_bridge1, specops_lens_bridge.o_bridge2, specops_lens_bridge.o_bridge3, specops_lens_bridge.o_bridge4, specops_lens_bridge.o_bridge5, specops_lens_bridge.o_bridge6]

def cleared():
    return crossed

# Dead, and not merely not there yet.
def fell(sq):
    return sq.was_reported_alive() and sq.alive_count() == 0

def send(squads, objective_row):
    for sq in squads:
        sq.set_objective(objective_row)
        sq.place()

# The far side's volume has an effect of its own, on from the start: who crosses its edge without the sword dies of the
# "Bane of the Swordless" (seen on the bridge, and at y 733 in the hall behind it). It is over with this fight.
def lift_the_bane():
    to_far_side_hop_on.deactivate()

def begin():
    # as in the Hellmouth: the pieces are there, unseen without their power
    for segment in pieces():
        segment.create()
        segment.set_device_power(0)
    to_far_side_hop_on.activate()
    for crystal in [no_crystal1_hill, no_crystal2_hill, no_crystal3_hill, no_crystal4_hill]:
        crystal.create()
    specops_bridge_sentinel_1.raise()
    specops_bridge_sentinel_2.raise()
    specops_bridge_sentinel_3.raise()
    specops_bridge_sentinel_4.raise()
    specops_lens_sigil.raise()
    sc_near_side.wake()
    sc_swordbearer.wake()
    sc_plate.wake()
    sc_far_side.wake()

# The near side, again and again while somebody of the party is there and nobody is over.
script sc_near_side():
    sleep_until(pm_near_side.test_any_inside())
    near = [sq_near_lower_thrall[0], sq_near_upper_thrall[0], sq_near_lower_aco[0], sq_near_upper_aco[0], sq_near_mid_thrall[0], sq_near_mid_thrall[1]]
    send(near, obj_nearside)
    while not somebody_is_over:
        for sq in near:
            if sq.held_down(near_away_seconds):
                sq.respawn()
        sleep(1)

script sc_swordbearer():
    sleep_until(pm_start_hill.test_any_inside())
    sleep(10)
    send([sq_red_knight], obj_nearside)
    while not gatekeepers_fell:
        if sq_red_knight.held_down(swordbearer_away_seconds):
            sq_red_knight.respawn()
        sleep(1)

# The bridge, from the near plate on: a piece at a time gets its power, and once the last has it all of them carry (D1 Reimagined's
# reading of a capture; o_bridge0 is the near end).
script sc_plate():
    for segment in pieces():
        sleep_until(specops_lens_sigil.occupied())
        sleep(segment_seconds)
        segment.set_device_power(1)
    # until its device is at 1 a piece is light without a floor (seen in the Abyss)
    for segment in pieces():
        segment.set_device_position(1)

script sc_far_side():
    sleep_until(pm_bridge_crossed.test_any_inside())
    somebody_is_over = true
    specops_lens_sigil_far.raise()
    send([sq_blue_knight[0], sq_far_left_thrall[0], sq_far_right_thrall[0], sq_far_left_aco[0], sq_far_right_aco[0]], obj_farside)
    sleep_until_timeout(fell(sq_blue_knight[0]), 60)
    send([sq_far_mid_wizard, sq_far_mid_thrall[0], sq_far_mid_thrall[1], sq_far_left_wizard, sq_far_right_wizard], obj_farside)
    sleep_until(fell(sq_blue_knight[0]))
    # the last of it: two waves from the three doors, and the two Gatekeepers with the second
    send([sq_final_thrall[0], sq_final_thrall[2], sq_final_thrall[4], sq_final_normal_knight[1], sq_final_normal_knight[5]], obj_finale)
    sleep(20)
    send([sq_final_thrall[1], sq_final_thrall[3], sq_final_thrall[5], sq_final_normal_knight[2], sq_final_normal_knight[3]], obj_finale)
    sq_boss_left.place()
    sq_boss_right.place()
    sleep_until(fell(sq_boss_left) and fell(sq_boss_right))
    gatekeepers_fell = true
    lift_the_bane()
    sleep_until(pt_complete.is_triggered())
    crossed = true
