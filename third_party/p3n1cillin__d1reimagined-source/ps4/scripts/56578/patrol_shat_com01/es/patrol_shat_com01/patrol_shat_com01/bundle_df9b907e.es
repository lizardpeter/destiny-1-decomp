# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\patrol_shat_com01\patrol_shat_com01\bundle_df9b907e.es
#
# Venus, slice set 120: the terminals of its 2 patrol beacons. Row: the names and how many. What the use of
# one starts is the root's (../patrol_shat_com01.es).

@activity_bundle(0xdf9b907e)
patrol_shat_com01_terminal patrol_terminal
patrol_shat_com01_terminal patrol_terminal_1

@startup()
script sc_patrol_terminals():
    patrol_terminal.arm()
    patrol_terminal_1.arm()
