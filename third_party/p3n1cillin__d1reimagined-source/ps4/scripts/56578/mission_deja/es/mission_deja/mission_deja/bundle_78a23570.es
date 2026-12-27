# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_deja\mission_deja\bundle_78a23570.es
#
# The bundle 0x78a23570, written only for the opening orders below.

@activity_bundle(0x78a23570)
object o_door_dummy

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded_1():
    o_door_dummy.create()
    o_door_dummy.set_device_position(1)
