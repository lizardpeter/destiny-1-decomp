# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_safari\quest_safari\bundle_726e51de.es
#
# The bundle 0x726e51de, written only for the opening orders below.

@activity_bundle(0x726e51de)
object vex_infinity_portal_gate

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
static_array<object, 7> candy_dynamic_objects
# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded_2():
    vex_infinity_portal_gate.create()
    vex_infinity_portal_gate.set_device_position(1)

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    candy_dynamic_objects[0].create()
    candy_dynamic_objects[1].create()
    candy_dynamic_objects[2].create()
    candy_dynamic_objects[3].create()
    candy_dynamic_objects[4].create()
    candy_dynamic_objects[5].create()
    candy_dynamic_objects[6].create()

@startup()
script sc_area():
    make_area()
