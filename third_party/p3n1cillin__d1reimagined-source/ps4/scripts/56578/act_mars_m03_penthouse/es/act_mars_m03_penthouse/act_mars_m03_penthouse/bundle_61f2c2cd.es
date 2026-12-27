# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_mars_m03_penthouse\act_mars_m03_penthouse\bundle_61f2c2cd.es
#
# The bundle 0x61f2c2cd, written only for the objects made when its area first loads.

@activity_bundle(0x61f2c2cd)
object o_vex_block_network_a

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    o_vex_block_network_a.snap_device_position(1)
    o_vex_block_network_a.create()

@startup()
script sc_area():
    make_area()
