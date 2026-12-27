# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_accel_com01\patrol_accel_com01\bundle_6d28e30a.es
#
# The Moon, slice set 48: the terminals of its 4 patrol beacons. Row: the names and how many. What the use of
# one starts is the root's (../patrol_accel_com01.es).

@activity_bundle(0x6d28e30a)
patrol_accel_com01_terminal patrol_terminal
patrol_accel_com01_terminal patrol_terminal_1
patrol_accel_com01_terminal patrol_terminal_2
patrol_accel_com01_terminal patrol_terminal_3

@startup()
script sc_patrol_terminals():
    patrol_terminal.arm()
    patrol_terminal_1.arm()
    patrol_terminal_2.arm()
    patrol_terminal_3.arm()
