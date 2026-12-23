# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m0_5_hangar\act_cosmo_m0_5_hangar.es
#
# Restoration, activity 166. Authored for the 56578 content rows. The 51539 live capture shows the
# opening interactions, the travel from the Steppes to the hangar and the squads served there. The
# 56578 Fukugen Daihon reference supplies the phase order, combat gates and the pacing of the
# waves and sequences. See the README for the loot stand-in.
#
#   act_cosmo_m0_5_hangar_mission1.esp  cosmo_m0_5_phase00_delta_s     use the two Ghost placements
#   act_cosmo_m0_5_hangar_mission2.esp  cosmo_m0_5_phase01_hangar      reach the hangar and kill the Ultra
#   act_cosmo_m0_5_hangar_mission3.esp  cosmo_m0_5_phase02_hangar      clear the three Vandals
#
# The slice-56 placement bundle, the two slice-104 encounter bundles and the dialogue bundle are
# bound by their 56578 export group ids.

@activity_bundle("act_cosmo_m0_5_hangar")
# The capture starts in delta_s (slice set 56) and reaches hangar (104) during phase 1. The hangar
# phase declares its destination region and waits for the bound entry trigger before placing its
# squads.
@activity("act_cosmo_m0_5_hangar")
@start_slice("delta_s", "cosmo_m0_5_phase00_delta_s")
@phase("cosmo_m0_5_phase00_delta_s", "delta_s")
@phase("cosmo_m0_5_phase01_hangar", "hangar")
@phase("cosmo_m0_5_phase02_hangar", "hangar")

act_cosmo_m0_5_hangar_mission1 cosmo_m0_5_phase00_delta_s
act_cosmo_m0_5_hangar_mission2 cosmo_m0_5_phase01_hangar
act_cosmo_m0_5_hangar_mission3 cosmo_m0_5_phase02_hangar

@startup()
script ss_act_cosmo_m0_5_hangar():
    print("script startup")
    c_lifetime_script_utilities.get_lifetime_sensor().set_state(e_activity_lifetime_state.pregame)
