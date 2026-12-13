# A Guardian Rises, the Breach: the Ghost powers the doors and lights. Ours: D1 Reimagined's
# scripts (third_party, read in place) leave this beat out.
#
# The order is D1 Reimagined's reading of the 01.24 reference recording (their
# missions/a_guardian_rises.json, JOIN205-207): the light-up start trigger, then about 22 s
# later the Breach's control, door and gating-light props are created. The move is their reading
# of a live capture (notes F41, F52): set_device_position(1) on o_breach_control and
# o_breach_gating_lights opens the grey barrier. The 2 s between creation and the move is theirs
# (JOIN210). o_breach_gating_back is not created: its bars block the way to the rifle (F41).
# Open values: the delays.
@activity_bundle(0xfc0e45a3)
object o_breach_control
object o_breach_doors_lights
object o_breach_gating_lights
player_trigger pt_nux_ghost_light_up_start

@startup()
script sc_breach_lights():
    sleep_until(pt_nux_ghost_light_up_start.is_triggered())
    sleep(22)
    o_breach_control.create()
    o_breach_doors_lights.create()
    o_breach_gating_lights.create()
    sleep(2)
    o_breach_control.set_device_position(1)
    o_breach_gating_lights.set_device_position(1)
