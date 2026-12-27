# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_destroyer\mission_destroyer\bundle_6cfde22e.es
#
# The bundle 0x6cfde22e, written only for the objects made when its area first loads.

@activity_bundle(0x6cfde22e)
static_array<object, 7> dynamic_objects

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    dynamic_objects[0].create()
    dynamic_objects[1].create()
    dynamic_objects[2].create()
    dynamic_objects[3].create()
    dynamic_objects[4].create()
    dynamic_objects[6].create()

@startup()
script sc_area():
    make_area()
