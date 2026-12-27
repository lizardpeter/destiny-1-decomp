# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_toaster\mission_toaster\bundle_30616f63.es
#
# The bundle 0x30616f63, written only for the objects made when its area first loads.

@activity_bundle(0x30616f63)
static_array<object, 20> dynamic_objects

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
    dynamic_objects[17].create()
    dynamic_objects[18].create()
    dynamic_objects[19].create()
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
