# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\moon_portal_2\moon_portal_2\bundle_651ac41f.es
#
# The bundle 0x651ac41f, written only for the objects made when its area first loads.

@activity_bundle(0x651ac41f)
static_array<object, 10> dynamics

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    dynamics[0].create()
    dynamics[1].create()
    dynamics[2].create()
    dynamics[3].create()
    dynamics[4].create()
    dynamics[5].create()
    dynamics[6].create()
    dynamics[7].create()
    dynamics[8].create()
    dynamics[9].create()

@startup()
script sc_area():
    make_area()
