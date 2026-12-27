# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_cosmo\ambient_cosmo\bundle_4e11ec55.es
#
# The bundle 0x4e11ec55, written only for the opening orders below.

@activity_bundle(0x4e11ec55)
object o_breach_control
object o_breach_gating_lights

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    o_breach_control.create()
    o_breach_control.set_device_position(1)
    o_breach_gating_lights.create()
    o_breach_gating_lights.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
