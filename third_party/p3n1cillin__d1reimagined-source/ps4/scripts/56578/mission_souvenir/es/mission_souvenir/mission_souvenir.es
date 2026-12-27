# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\mission_souvenir\mission_souvenir.es
#
# Last Rites (world mission_souvenir; activity 268 and the activities that name the same world).
# The root starts nothing of its own: it declares the six phase rows it plays from its bundle
# (named mission_souvenir: the FNV-1 of that name is the bundle's group id) in the order they are
# played, and each phase is the mission file beside it. Authored for this project from the rows of
# the content export; the start slice, the objective order and the slice sequence come from one
# run of the live capture (Xbox 360, build 51539) of this same world (provenance label capture);
# the abyss phase (abyss_phase) is not seen change in that run: it is placed first because
# goto_lens_objective goes active while the client is in slice set 0 (inferred); the flow inside a
# phase is read from row names and is ours or inferred wherever it says so. It is not Bungie's
# script (see the README beside the scripts). The bundle lists the phases in no order. The
# mission's dialogue and music sequences and its cinematics are not written, and nothing answers
# its checkpoints' triggers.
#
#   mission_souvenir_mission1.esp  abyss_phase              cross the abyss to the lens
#   mission_souvenir_mission2.esp  lens_bridge_phase        go to the lens, get the key, summon the bridge
#   mission_souvenir_mission3.esp  lens_hallway_phase       go to the funeral
#   mission_souvenir_mission4.esp  lens_funeral_phase       the funeral, the coffin
#   mission_souvenir_mission5.esp  lens_bomb_phase          survive the Taken
#   mission_souvenir_mission6.esp  lens_outro_phase         the end (the teleport, then complete)
#
# The encounters are the mission's own bundles; none has a name found, so each is a file named for
# its group id. Which phase and objective a squad belongs to is ours; that one run of the live
# capture serves it, and in which order, is capture (see the README). The abyss bundle
# (0x23064a8e, slice set 0) is in part; the slice set 16 bundle (0x8962f2a4) is not written.

@activity_bundle("mission_souvenir")
# The regions are the slice sets' own (FNV-1 of the names equals the region hashes: lens is slice
# set 32 and abyss slice set 0; the region name of slice set 16 was not found). One run of the
# live capture (Xbox 360, build 51539) shows the client report slice 0 first (the first objective
# goes active there) and then slice 32. The script starts at 0, in abyss_phase, as the activity
# table does (the fixture's); the other five phases play in lens (32). The capture is of one run:
# it gives the order and the slices, not timings, and no timing is taken from it.
# slices: one run of the live capture (Xbox 360, build 51539); test targets, not constants
@activity("mission_souvenir")
@start_slice("abyss", "abyss_phase")
@phase("abyss_phase", "abyss")
@phase("lens_bridge_phase", "lens")
@phase("lens_hallway_phase", "lens")
@phase("lens_funeral_phase", "lens")
@phase("lens_bomb_phase", "lens")
@phase("lens_outro_phase", "lens")

mission_souvenir_mission1 abyss_phase
mission_souvenir_mission2 lens_bridge_phase
mission_souvenir_mission3 lens_hallway_phase
mission_souvenir_mission4 lens_funeral_phase
mission_souvenir_mission5 lens_bomb_phase
mission_souvenir_mission6 lens_outro_phase

# flags every player holds for the whole activity (recorded; no name found for them)
activity_flag player1_activity_flag

@startup()
script ss_mission_souvenir():
    print("script startup")
    player1_activity_flag.import_only_bind("0xF7FE486F")
    player1_activity_flag.activate()
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
