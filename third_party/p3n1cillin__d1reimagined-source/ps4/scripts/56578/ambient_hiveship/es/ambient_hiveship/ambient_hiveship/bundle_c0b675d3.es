# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_hiveship\ambient_hiveship\bundle_c0b675d3.es
#
# The bundle 0xc0b675d3, written only for the opening orders below.

@activity_bundle(0xc0b675d3)
ambient_hiveship_rec_gateway gateway

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
ambient_hiveship_rec_ring_of_blood_aod_floor ring_of_blood_aod_floor
trigger_volume arena_spawn_override_volume
trigger_group arena_spawn_override_toggle bind(arena_spawn_override_volume)
trigger_volume pit_high_spawn_override_volume
trigger_group pit_high_spawn_override_toggle bind(pit_high_spawn_override_volume)
trigger_volume pit_low_spawn_override_volume
trigger_group pit_low_spawn_override_toggle bind(pit_low_spawn_override_volume)
# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    gateway.gateway_device.create()
    gateway.gateway_device.set_device_position(1)

@startup()
script sc_recorded():
    ring_of_blood_aod_floor.remove_fire_debuff_toggle.deactivate()
    ring_of_blood_aod_floor.safe_area_back_toggle.deactivate()
    ring_of_blood_aod_floor.safe_area_left_toggle.deactivate()
    ring_of_blood_aod_floor.safe_area_right_toggle.deactivate()
    ring_of_blood_aod_floor.safe_area_middle_toggle.deactivate()
    ring_of_blood_aod_floor.safe_area_bottom_toggle.deactivate()
    arena_spawn_override_toggle.deactivate()
    pit_high_spawn_override_toggle.deactivate()
    pit_low_spawn_override_toggle.deactivate()
    open_recorded()
