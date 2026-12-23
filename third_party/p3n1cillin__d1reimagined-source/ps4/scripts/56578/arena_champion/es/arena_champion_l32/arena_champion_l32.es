# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\arena_champion_l32\arena_champion_l32.es
#
# The Forever Eater, the Prison of Elders level the live captures call level 32 (activity row 28,
# hash 0x7ba82b47; world arena_champion). The root declares the three phase rows of its bundle
# (arena_champion: the FNV-1 of that name is the bundle's group id, 0x31c6d538) in the order they
# are played, and each phase is the mission file beside it: phase_prison_intro, phase_prison_main
# (all 5 rounds) and phase_prison_treasure_room. The start is the prison region, slice set 8 (the
# FNV-1 of "prison" is the slice set's region hash). Authored for this project from the rows of
# the content export and the order of one live capture (Xbox 360, build 51539); the squads, twists
# and bosses are that capture's, the offsets and waits are ours. It is not Bungie's script (see
# the README beside the scripts).

@activity_bundle("arena_champion")
@activity("arena_champion_l32")
@start_slice("prison", "phase_prison_intro")
@phase("phase_prison_intro", "prison")
@phase("phase_prison_main", "prison")
@phase("phase_prison_treasure_room", "prison")

arena_champion_l32_mission1 phase_prison_intro
arena_champion_l32_mission2 phase_prison_main
arena_champion_l32_mission3 phase_prison_treasure_room

@startup()
script ss_arena_champion_l32():
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
