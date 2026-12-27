# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\strike_vampire\strike_vampire\bundle_26f3186d.es
#
# The bundle 0x26f3186d, written only for the objects made when its area first loads.

@activity_bundle(0x26f3186d)
object o_gate_rush

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    o_gate_rush.create()
    o_gate_rush.set_device_position(1)

@startup()
script sc_area():
    make_area()
