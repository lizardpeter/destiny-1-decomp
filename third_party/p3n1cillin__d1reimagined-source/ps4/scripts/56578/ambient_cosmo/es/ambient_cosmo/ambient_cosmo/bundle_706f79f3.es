# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_cosmo\ambient_cosmo\bundle_706f79f3.es
#
# The bundle 0x706f79f3, written only for the opening orders below.

@activity_bundle(0x706f79f3)
object o_door01

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    o_door01.create()
    o_door01.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
