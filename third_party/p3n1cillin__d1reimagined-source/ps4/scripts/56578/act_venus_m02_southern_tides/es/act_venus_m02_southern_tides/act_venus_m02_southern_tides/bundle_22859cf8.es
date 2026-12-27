# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m02_southern_tides\act_venus_m02_southern_tides\bundle_22859cf8.es
#
# The bundle 0x22859cf8, written only for the opening orders below.

@activity_bundle(0x22859cf8)
object o_m1_sensor_cage_a

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded_1():
    o_m1_sensor_cage_a.create()
    o_m1_sensor_cage_a.set_device_position(1)
