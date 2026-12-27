# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_lithium\quest_lithium\bundle_f1e9b7f2.es
#
# The bundle 0xf1e9b7f2, written only for the objects made when its area first loads.

@activity_bundle(0xf1e9b7f2)
quest_lithium_rec_sp_shared_rubicon sp_shared_rubicon

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    sp_shared_rubicon.dynamics[0].create()
    sp_shared_rubicon.dynamics[10].create()
    sp_shared_rubicon.dynamics[11].create()
    sp_shared_rubicon.dynamics[12].create()
    sp_shared_rubicon.dynamics[13].create()
    sp_shared_rubicon.dynamics[14].create()
    sp_shared_rubicon.dynamics[15].create()
    sp_shared_rubicon.dynamics[16].create()
    sp_shared_rubicon.dynamics[17].create()
    sp_shared_rubicon.dynamics[18].create()
    sp_shared_rubicon.dynamics[19].create()
    sp_shared_rubicon.dynamics[1].create()
    sp_shared_rubicon.dynamics[2].create()
    sp_shared_rubicon.dynamics[3].create()
    sp_shared_rubicon.dynamics[4].create()
    sp_shared_rubicon.dynamics[5].create()
    sp_shared_rubicon.dynamics[6].create()
    sp_shared_rubicon.dynamics[7].create()
    sp_shared_rubicon.dynamics[8].create()
    sp_shared_rubicon.dynamics[9].create()

@startup()
script sc_area():
    make_area()
