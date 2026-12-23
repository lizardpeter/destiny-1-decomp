# A Guardian Rises, the Breach: the Ghost powers the doors and lights. Ours: D1 Reimagined's
# scripts (third_party, read in place) leave this beat out.
#
# The order is D1 Reimagined's reading of the 01.24 reference recording (their
# missions/a_guardian_rises.json, JOIN205-207): the light-up start trigger, then about 22 s
# later the Breach's control, door and gating-light props are created, and 2 s after that all
# three are moved to position 1 (JOIN210: with the command on the control, door and gating-light
# props the grey barrier opens; their activation step, fixtures/56578/mission/agr-b-activate-c.txt,
# moves the same three). Their later notes (F41) name only the control and the gating lights;
# moving those two left the barrier closed here. o_breach_gating_back is not created: its bars
# block the way to the rifle (F41). Open values: the delays.
@activity_bundle(0xfc0e45a3)
object o_breach_control
object o_breach_doors_lights
object o_breach_gating_lights
player_trigger pt_nux_ghost_light_up_start
player_trigger pt_nux_ghost_light_up_continue
player_trigger pt_nux_first_fallen_wall_climb

@startup()
script sc_breach_lights():
    # the two behind it are for a player who was past the first before the Breach had loaded
    sleep_until(pt_nux_ghost_light_up_start.is_triggered() or pt_nux_ghost_light_up_continue.is_triggered() or pt_nux_first_fallen_wall_climb.is_triggered())
    sleep(22)
    o_breach_control.create()
    o_breach_doors_lights.create()
    o_breach_gating_lights.create()
    sleep(2)
    o_breach_control.set_device_position(1)
    o_breach_doors_lights.set_device_position(1)
    o_breach_gating_lights.set_device_position(1)
