# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\ambient_moon\ambient_moon\bundle_43f9e8c3.es
#
# The bundle 0x43f9e8c3, written only for the opening orders below.

@activity_bundle(0x43f9e8c3)
object o_gate_blocker
object o_gate_exit
object o_gate_intro

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    o_gate_blocker.create()
    o_gate_blocker.set_device_position(1)
    o_gate_exit.create()
    o_gate_exit.set_device_position(1)
    o_gate_intro.create()
    o_gate_intro.set_device_position(1)

@startup()
script sc_recorded():
    open_recorded()
