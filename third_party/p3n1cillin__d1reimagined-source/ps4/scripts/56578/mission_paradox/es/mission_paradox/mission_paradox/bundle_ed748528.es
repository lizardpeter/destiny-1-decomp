# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_paradox\mission_paradox\bundle_ed748528.es
#
# The bundle 0xed748528, written only for the objects made when its area first loads.

@activity_bundle(0xed748528)
static_array<object, 3> teleporter_destination_objects
object teleporter_source_object

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    teleporter_destination_objects[0].create()
    teleporter_destination_objects[1].create()
    teleporter_destination_objects[2].create()
    teleporter_source_object.create()

@startup()
script sc_area():
    make_area()
