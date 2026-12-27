# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_hiveship\ambient_hiveship\bundle_f5e6b957.es
#
# The bundle 0xf5e6b957, written only for the opening orders below.

@activity_bundle(0xf5e6b957)
device hull_door_device

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    hull_door_device.create()
    hull_door_device.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
