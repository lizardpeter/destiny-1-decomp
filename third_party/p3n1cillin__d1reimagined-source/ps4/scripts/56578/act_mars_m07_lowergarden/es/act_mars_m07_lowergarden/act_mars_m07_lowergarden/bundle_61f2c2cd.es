# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_mars_m07_lowergarden\act_mars_m07_lowergarden\bundle_61f2c2cd.es
#
# The bundle 0x61f2c2cd, written only for the objects made when its area first loads.

@activity_bundle(0x61f2c2cd)
static_array<object, 10> can_dynamics

object o_vex_block_network_a
# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    can_dynamics[0].create()
    can_dynamics[1].create()
    can_dynamics[2].create()
    can_dynamics[3].create()
    can_dynamics[4].create()
    can_dynamics[5].create()
    can_dynamics[6].create()
    can_dynamics[7].create()
    can_dynamics[8].create()
    can_dynamics[9].create()
    o_vex_block_network_a.snap_device_position(1)
    o_vex_block_network_a.create()

@startup()
script sc_area():
    make_area()
