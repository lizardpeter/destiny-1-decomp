# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_hiveship\ambient_hiveship\bundle_6c4aec54.es
#
# The bundle 0x6c4aec54, written only for the opening orders below.

@activity_bundle(0x6c4aec54)
device stern_door_device

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    stern_door_device.create()
    stern_door_device.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
