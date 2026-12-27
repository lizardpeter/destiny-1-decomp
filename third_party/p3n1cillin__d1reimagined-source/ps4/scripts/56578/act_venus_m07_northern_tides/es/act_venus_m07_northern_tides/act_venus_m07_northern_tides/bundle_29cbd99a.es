# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m07_northern_tides\act_venus_m07_northern_tides\bundle_29cbd99a.es
#
# The bundle 0x29cbd99a, written only for the objects made when its area first loads.

@activity_bundle(0x29cbd99a)
act_venus_m07_northern_tides_rec_loot_venus_baby_shat_1 loot_venus_baby_shat_1

# objects a recording of the original has from the moment the area loads: made when it first does
def make_area():
    loot_venus_baby_shat_1.dynamic_object_candy[0].create()
    loot_venus_baby_shat_1.dynamic_object_candy[10].create()
    loot_venus_baby_shat_1.dynamic_object_candy[11].create()
    loot_venus_baby_shat_1.dynamic_object_candy[12].create()
    loot_venus_baby_shat_1.dynamic_object_candy[13].create()
    loot_venus_baby_shat_1.dynamic_object_candy[14].create()
    loot_venus_baby_shat_1.dynamic_object_candy[15].create()
    loot_venus_baby_shat_1.dynamic_object_candy[16].create()
    loot_venus_baby_shat_1.dynamic_object_candy[17].create()
    loot_venus_baby_shat_1.dynamic_object_candy[18].create()
    loot_venus_baby_shat_1.dynamic_object_candy[19].create()
    loot_venus_baby_shat_1.dynamic_object_candy[1].create()
    loot_venus_baby_shat_1.dynamic_object_candy[2].create()
    loot_venus_baby_shat_1.dynamic_object_candy[3].create()
    loot_venus_baby_shat_1.dynamic_object_candy[4].create()
    loot_venus_baby_shat_1.dynamic_object_candy[5].create()
    loot_venus_baby_shat_1.dynamic_object_candy[6].create()
    loot_venus_baby_shat_1.dynamic_object_candy[7].create()
    loot_venus_baby_shat_1.dynamic_object_candy[8].create()
    loot_venus_baby_shat_1.dynamic_object_candy[9].create()

@startup()
script sc_area():
    make_area()
