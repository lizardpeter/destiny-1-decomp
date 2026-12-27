# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_safari\quest_safari\bundle_df991594.es
#
# The bundle 0xdf991594, written only for the objects made when its area first loads.

@activity_bundle(0xdf991594)
static_array<object, 20> dynamic_object_candy

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    dynamic_object_candy[0].create()
    dynamic_object_candy[10].create()
    dynamic_object_candy[11].create()
    dynamic_object_candy[12].create()
    dynamic_object_candy[13].create()
    dynamic_object_candy[14].create()
    dynamic_object_candy[15].create()
    dynamic_object_candy[16].create()
    dynamic_object_candy[17].create()
    dynamic_object_candy[18].create()
    dynamic_object_candy[19].create()
    dynamic_object_candy[1].create()
    dynamic_object_candy[2].create()
    dynamic_object_candy[3].create()
    dynamic_object_candy[4].create()
    dynamic_object_candy[5].create()
    dynamic_object_candy[6].create()
    dynamic_object_candy[7].create()
    dynamic_object_candy[8].create()
    dynamic_object_candy[9].create()

@startup()
script sc_area():
    make_area()
