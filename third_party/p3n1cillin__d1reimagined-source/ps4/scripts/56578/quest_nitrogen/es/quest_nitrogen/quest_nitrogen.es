# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_nitrogen\quest_nitrogen.es
#
# Blood in the Garden (world quest_nitrogen; activity 253). The root starts nothing of its own: it
# declares the two phase rows of its bundle (named quest_nitrogen: the FNV-1 of that name is the
# bundle's group id) in the order they are played, and each phase is the mission file beside it.
# Authored for this project from the rows of the content export. There is one live capture of this
# world (Xbox 360, build 51539); it backs only the world's identity and its start slice. No
# objective timeline was taken from it: the order of the phases, objectives and slices is inferred
# from the row names (the phase rows are nitrogen_lower_garden_goto_phase and
# nitrogen_lower_garden_main_phase; the export lists them main first, so their order is read from
# the names (go to the lower garden, then the fight there) and is ours); the way to confirm it is
# a lab run. Every objective order and squad assignment here is ours or inferred.. It is not
# Bungie's script (see the README beside the scripts). There is no end phase row: the last phase
# completes the activity. The music and checkpoints are not written.
#
#   quest_nitrogen_mission1.esp  nitrogen_lower_garden_goto_phase   go to the lower garden (the start)
#   quest_nitrogen_mission2.esp  nitrogen_lower_garden_main_phase   the lower garden fight and the boss, the end (inferred last)
#
# The encounter is the mission's own bundle (0x1e92ac86, served in slice set 104 only); no name
# was found for it, so it is a file named for its group id. Which squad belongs to which wave is
# ours (inferred from the row names; see the README). The mission's music and the bundles the
# world's other slice sets serve (the public events) are not written.

@activity_bundle("quest_nitrogen")
# The regions are the slice sets' own (FNV-1 of the name equals the region hash: uppergarden is
# slice set 200 and lowergarden 104). Slice set 200 is the start slice of the live capture
# (activity 253 starts there in the world table): the goto phase is played there, the main phase
# in lowergarden, which serves the encounter bundle. The world has 29 slice sets: the others are
# served by none of the phases and are not written.
# slices: the start slice is the live capture's; the phases' regions are inferred from the row names
@activity("quest_nitrogen")
@start_slice("uppergarden", "nitrogen_lower_garden_goto_phase")
@phase("nitrogen_lower_garden_goto_phase", "uppergarden")
@phase("nitrogen_lower_garden_main_phase", "lowergarden")

quest_nitrogen_mission1 nitrogen_lower_garden_goto_phase
quest_nitrogen_mission2 nitrogen_lower_garden_main_phase
object o_door_lowergarden

@startup()
script ss_quest_nitrogen():
    open_recorded()
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)

# recorded opening orders: the rows and that the original opens them are recorded; the moment (this start) is ours
def open_recorded():
    o_door_lowergarden.create()
    o_door_lowergarden.set_device_position(1)
