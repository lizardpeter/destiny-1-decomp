# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_hiveship\ambient_hiveship\bundle_02a9932b.es
#
# The bundle 0x02a9932b, written only for the opening orders below.

@activity_bundle(0x02a9932b)
device breech_door_device
device wall_door_device

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    breech_door_device.create()
    breech_door_device.set_device_position(1)
    wall_door_device.create()
    wall_door_device.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
