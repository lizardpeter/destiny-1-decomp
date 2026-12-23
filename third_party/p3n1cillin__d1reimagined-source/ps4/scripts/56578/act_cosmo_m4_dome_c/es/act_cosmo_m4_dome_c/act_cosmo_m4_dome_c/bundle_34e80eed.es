# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m4_dome_c\act_cosmo_m4_dome_c\bundle_34e80eed.es
#
# The array area: the bundle 0x34e80eed (slice set 0). Its Fallen and Hive groups are placed
# together once the party is in the array (ours), each pointed at its group's objective first;
# names, groups and squad counts are the export's rows. Ours: each Fallen squad that falls counts
# as one dead Ghost; the pick-up itself (the loot row, type 35) is not written. The strike groups
# of the bundle are not placed.

@activity_bundle(0x34e80eed)
act_cosmo_m4_dome_c_group1 amb_smpl_fallen_valley01
act_cosmo_m4_dome_c_group2 amb_smpl_fallen_helipad01
act_cosmo_m4_dome_c_group2 amb_smpl_fallen_domec01
act_cosmo_m4_dome_c_group1 amb_smpl_hive_frontdoor01
act_cosmo_m4_dome_c_group1 amb_smpl_hive_basement02
act_cosmo_m4_dome_c_group1 amb_smpl_hive_helipad01
act_cosmo_m4_dome_c_group1 amb_smpl_hive_domec01
act_cosmo_m4_dome_c_group1 amb_ambush_underpad

def place_group(squads):
    for sq in squads:
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    for sq in squads:
        if sq.alive_count() > 0:
            return false
    return true

def arrays_dead(groups):
    for group in groups:
        for sq in group:
            if sq.alive_count() > 0:
                return false
    return true

def squads_dead(squads, groups):
    return group_dead(squads) and arrays_dead(groups)

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

def place_all():
    amb_smpl_fallen_valley01.place_all()
    amb_smpl_fallen_helipad01.place_all()
    amb_smpl_fallen_domec01.place_all()
    amb_smpl_hive_frontdoor01.place_all()
    amb_smpl_hive_basement02.place_all()
    amb_smpl_hive_helipad01.place_all()
    amb_smpl_hive_domec01.place_all()
    amb_ambush_underpad.place_all()

# the dead Ghosts (ours): one for each of the five Fallen squads that has fallen; all of them once no Fallen squad is left to drop one
# (the game never showed the others), so the mission cannot hang on them
def ghosts():
    if amb_smpl_fallen_valley01.all_gone() and amb_smpl_fallen_helipad01.all_gone() and amb_smpl_fallen_domec01.all_gone():
        return 5
    n = 0
    n = n + amb_smpl_fallen_valley01.fallen()
    n = n + amb_smpl_fallen_helipad01.fallen()
    n = n + amb_smpl_fallen_domec01.fallen()
    return n
