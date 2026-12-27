# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_deltas_com01\patrol_deltas_com01\bundle_c2f6c08e.es
#
# The Cosmodrome, slice set 160: the terminals of its 3 patrol beacons. Row: the names and how many. What the use of
# one starts is the root's (../patrol_deltas_com01.es).

@activity_bundle(0xc2f6c08e)
patrol_deltas_com01_terminal patrol_terminal
patrol_deltas_com01_terminal patrol_terminal_1
patrol_deltas_com01_terminal patrol_terminal_2

@startup()
script sc_patrol_terminals():
    patrol_terminal.arm()
    patrol_terminal_1.arm()
    patrol_terminal_2.arm()
