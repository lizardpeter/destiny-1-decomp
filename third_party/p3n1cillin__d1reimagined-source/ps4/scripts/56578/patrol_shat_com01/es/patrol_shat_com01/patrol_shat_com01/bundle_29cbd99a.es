# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_shat_com01\patrol_shat_com01\bundle_29cbd99a.es
#
# Venus, slice set 24, where the patrol starts: a private area, so its beacon's post is the patrol's own host's too. Row: the
# name. Ours: it is there from the start.

@activity_bundle(0x29cbd99a)
static_array<object, 1> patrol_beacons

@startup()
script sc_patrol_beacons():
    patrol_beacons[0].create()
