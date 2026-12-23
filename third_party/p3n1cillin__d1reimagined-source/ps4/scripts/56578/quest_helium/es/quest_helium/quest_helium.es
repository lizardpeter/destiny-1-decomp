# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_helium\quest_helium.es
#
# Shadow Call (world quest_helium; activity 243). The root starts nothing of its own: it declares
# the one phase row of its bundle (named quest_helium: the FNV-1 of that name is the bundle's
# group id), and that phase is the mission file beside it. Authored for this project from the rows
# of the content export. There is one live capture of this world (Xbox 360, build 51539); it backs
# only the world's identity and its start slice. No objective timeline was taken from it: the
# order of the phases, objectives and slices is inferred from the row names (there is one phase
# row, helium_ball_main_phase, and one objective, helium_main_ball_objective; what happens inside
# the phase is ours); the way to confirm it is a lab run. Every objective order and squad
# assignment here is ours or inferred.. It is not Bungie's script (see the README beside the
# scripts). The phase is the whole mission: its last wait completes the activity. The dialogue and
# music sequences and checkpoints are not written.
#
#   quest_helium_mission1.esp  helium_ball_main_phase         the Taken and the Hive on the way up, the boss (the whole mission)
#
# The encounter is the mission's own bundle (0x45b25feb, served in slice set 8 only); no name was
# found for it, so it is a file named for its group id. Which squad belongs to which floor is ours
# (inferred from the row names; see the README). The mission's dialogue bundle (0xbe7daf71: three
# sequences cdm_hel_*) and music, and the bundles the world's other slice sets serve (the public
# events), are not written.

@activity_bundle("quest_helium")
# The region is the slice set's own: slice set 8 (region hash 0x69f9e3f6; no name was found for
# it) serves the encounter bundle, and it is the start slice of the live capture (activity 243
# starts there in the world table). The world has 22 slice sets: the others are public and are not
# written.
# slices: the start slice is the live capture's; the region has no name we found
@activity("quest_helium")
@start_slice(0x69f9e3f6, "helium_ball_main_phase")
@phase("helium_ball_main_phase", 0x69f9e3f6)

quest_helium_mission1 helium_ball_main_phase

@startup()
script ss_quest_helium():
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
