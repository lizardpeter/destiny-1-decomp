# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mars_portal_1\mars_portal_1\bundle_4b13d95c.es
#
# The bundle 0x4b13d95c, written only for the objects made when its area first loads.

@activity_bundle(0x4b13d95c)
static_array<object, 10> candy_dynamic_objects

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[6].create()
    candy_dynamic_objects[9].create()

@startup()
script sc_area():
    make_area()
