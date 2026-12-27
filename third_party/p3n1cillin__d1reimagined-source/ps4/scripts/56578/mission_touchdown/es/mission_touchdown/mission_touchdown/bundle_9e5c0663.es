# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_touchdown\mission_touchdown\bundle_9e5c0663.es
#
# The bundle 0x9e5c0663, written only for the objects made when its area first loads.

@activity_bundle(0x9e5c0663)
static_array<object, 17> dynamic_objects

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    dynamic_objects[0].create()
    dynamic_objects[10].create()
    dynamic_objects[11].create()
    dynamic_objects[12].create()
    dynamic_objects[13].create()
    dynamic_objects[14].create()
    dynamic_objects[15].create()
    dynamic_objects[16].create()
    dynamic_objects[1].create()
    dynamic_objects[2].create()
    dynamic_objects[3].create()
    dynamic_objects[4].create()
    dynamic_objects[5].create()
    dynamic_objects[6].create()
    dynamic_objects[7].create()
    dynamic_objects[8].create()
    dynamic_objects[9].create()

@startup()
script sc_area():
    make_area()
