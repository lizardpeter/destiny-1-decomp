# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m6_reactor\act_moon_m6_reactor\bundle_26f3186d.es
#
# The bundle 0x26f3186d, written only for the opening orders below.

@activity_bundle(0x26f3186d)
object o_gate_rush

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded_1():
    o_gate_rush.create()
    o_gate_rush.set_device_position(1)
