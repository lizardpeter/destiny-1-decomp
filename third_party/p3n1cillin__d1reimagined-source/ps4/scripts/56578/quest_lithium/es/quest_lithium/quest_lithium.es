# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_lithium\quest_lithium.es
#
# Knock Knock (world quest_lithium; activity 246). The root starts nothing of its own: it declares
# the three phase rows of its bundle (named quest_lithium: the FNV-1 of that name is the bundle's
# group id) in the order they are played, and each phase is the mission file beside it. Authored
# for this project from the rows of the content export. There is one live capture of this world
# (Xbox 360, build 51539); it backs only the world's identity and its start slice. No objective
# timeline was taken from it: the order of the phases, objectives and slices is inferred from the
# row names (the phase rows are lithium_rubicon_goto_phase, lithium_mesa_goto_phase and
# lithium_mesa_main_phase; the export lists them in the order main, mesa goto, rubicon goto, so
# their order is read from the names (go to Rubicon, go to the mesa, the mesa's main fight) and is
# ours); the way to confirm it is a lab run. Every objective order and squad assignment here is
# ours or inferred.. It is not Bungie's script (see the README beside the scripts). The bundle
# lists the phases in no order. There is no end phase row: the last phase completes the activity.
# The sequences and music and checkpoints are not written.
#
#   quest_lithium_mission1.esp  lithium_rubicon_goto_phase     go to Rubicon (the start)
#   quest_lithium_mission2.esp  lithium_mesa_goto_phase        go to the mesa
#   quest_lithium_mission3.esp  lithium_mesa_main_phase        the mesa fight and the boss, the end (inferred last)
#
# The encounter is the mission's own bundle (0x75bb76f0, served in slice set 112 only); no name
# was found for it, so it is a file named for its group id. Which phase a squad belongs to and the
# order of the waves is ours (inferred from the row names; see the README). The mission's
# sequences bundle (0x525631ef: msm_lit_*) and music, the rubicon bundle (0xf1e9b7f2, slice set
# 160, whose encounter and boss no phase row names) and the bundles the world's other slice sets
# serve (the public events) are not written.

@activity_bundle("quest_lithium")
# The regions are the slice sets' own (FNV-1 of the name equals the region hash: mesa is slice set
# 112). The first two phases are played in slice set 8, the start slice of the live capture
# (activity 246 starts there in the world table; its region hash 0x6d64aa42 has no name we found,
# so it is written as the hash): that is where the party is while it goes to Rubicon and then to
# the mesa (ours: no phase row says where a goto phase is played). The world has 29 slice sets:
# the others are served by none of the phases and are not written.
# slices: the start slice is the live capture's; the phases' regions are ours (inferred from the row names)
@activity("quest_lithium")
@start_slice(0x6d64aa42, "lithium_rubicon_goto_phase")
@phase("lithium_rubicon_goto_phase", 0x6d64aa42)
@phase("lithium_mesa_goto_phase", 0x6d64aa42)
@phase("lithium_mesa_main_phase", "mesa")

quest_lithium_mission1 lithium_rubicon_goto_phase
quest_lithium_mission2 lithium_mesa_goto_phase
quest_lithium_mission3 lithium_mesa_main_phase

@startup()
script ss_quest_lithium():
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
