# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_deja\mission_deja\bundle_c1381be8.es
#
# The bundle 0xc1381be8, written only for the objects made when its area first loads.

@activity_bundle(0xc1381be8)
object teleporter_object

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    teleporter_object.create()

@startup()
script sc_area():
    make_area()
