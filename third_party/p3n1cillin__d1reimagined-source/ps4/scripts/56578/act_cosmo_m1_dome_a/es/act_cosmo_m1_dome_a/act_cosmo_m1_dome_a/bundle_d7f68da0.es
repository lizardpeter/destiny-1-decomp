# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m1_dome_a\act_cosmo_m1_dome_a\bundle_d7f68da0.es
#
# The bundle 0xd7f68da0, written only for the objects made when its area first loads.

@activity_bundle(0xd7f68da0)
static_array<object, 10> candy_dynamic_objects

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[6].create()
    candy_dynamic_objects[7].create()
    candy_dynamic_objects[8].create()
    candy_dynamic_objects[9].create()

@startup()
script sc_area():
    make_area()
