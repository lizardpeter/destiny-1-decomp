# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\venus_portal_2_redux\venus_portal_2_redux\bundle_430a25d3.es
#
# The bundle 0x430a25d3, written only for the opening orders below.

@activity_bundle(0x430a25d3)
device d_zerog

# recorded opening orders: made as the phase starts, opened at the step below
def make_recorded_7():
    d_zerog.create()

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this step) is ours
def open_recorded_7():
    d_zerog.set_device_position(1)
