# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_paper\quest_paper.es
#
# A Spark in Shadow (world quest_paper; activity 258). The root starts nothing of its own: it
# declares the five phase rows of its bundle (named quest_paper: the FNV-1 of that name is the
# bundle's group id) in the order they are played, and each phase is the mission file beside it.
# Authored for this project from the rows of the content export. There is no live capture of this
# world (no run of the live capture, Xbox 360, build 51539, exists for it): the order of its
# phases, objectives and slices is inferred from the row names (the phase rows are opening_cri,
# goto_lobby, goto_subway, subway_action and subway_boss, and their objectives are named
# goto_lobby, goto_subway, find_vekron and kill_vekron; the export lists the phases in the order
# opening, goto_lobby, subway_action, goto_subway, boss, so the order is read from the names and
# is ours); the way to confirm it is a lab run. Every start slice, objective order and squad
# assignment here is ours or inferred.. It is not Bungie's script (see the README beside the
# scripts). There is no end phase row: the last phase completes the activity. The music and
# checkpoints are not written.
#
#   quest_paper_mission1.esp  opening_cri_phase        the opening cinematic (the start)
#   quest_paper_mission2.esp  goto_lobby_phase         go to the lobby
#   quest_paper_mission3.esp  goto_subway_phase        the lobby fight, go to the subway
#   quest_paper_mission4.esp  subway_action_phase      the subway fights, find Vekron
#   quest_paper_mission5.esp  subway_boss_phase        kill Vekron, the end (inferred last)
#
# The encounters are the mission's own bundles (the lobby's is served in slice set 96 and the
# subway's in 176; no other world serves either); no name was found for either, so each is a file
# named for its group id. The boss's squads are rows of the phase bundle. Which phase a squad
# belongs to and the order of the groups is ours (inferred from the row names; see the README).
# The mission's music and the bundles the world's other slice sets serve (the public events) are
# not written.

@activity_bundle("quest_paper")
# The regions are the slice sets' own (FNV-1 of the name equals the region hash: lobby is slice
# sets 96 and 97, subway 176 and transit 192). The first phase starts in lobby, the region of
# slice set 97, whose state hash is the FNV-1 of opening_cri_phase (inferred: a state belongs to
# the mission phase it is named for). The world has 30 slice sets: the others are served by none
# of the phases and are not written.
# slices: inferred from the row names and the slice state hashes (no capture); test targets, not constants
@activity("quest_paper")
@start_slice("lobby", "opening_cri_phase")
@phase("opening_cri_phase", "lobby")
@phase("goto_lobby_phase", "lobby")
@phase("goto_subway_phase", "lobby")
@phase("subway_action_phase", "subway")
@phase("subway_boss_phase", "subway")

quest_paper_mission1 opening_cri_phase
quest_paper_mission2 goto_lobby_phase
quest_paper_mission3 goto_subway_phase
quest_paper_mission4 subway_action_phase
quest_paper_mission5 subway_boss_phase

@startup()
script ss_quest_paper():
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
