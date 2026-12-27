# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m02_southern_tides\act_venus_m02_southern_tides\bundle_e7880c24.es
#
# The bundle 0xe7880c24, written only for the objects made when its area first loads.

@activity_bundle(0xe7880c24)
object o_vex_network_block_a

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    o_vex_network_block_a.snap_device_position(1)
    o_vex_network_block_a.create()

@startup()
script sc_area():
    make_area()
