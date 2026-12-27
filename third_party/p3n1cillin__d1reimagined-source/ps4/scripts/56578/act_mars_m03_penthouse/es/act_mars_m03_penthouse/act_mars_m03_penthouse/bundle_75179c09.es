# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_mars_m03_penthouse\act_mars_m03_penthouse\bundle_75179c09.es
#
# The bundle 0x75179c09, written only for the opening orders below.

@activity_bundle(0x75179c09)
object o_door

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded_1():
    o_door.create()
    o_door.set_device_position(1)
