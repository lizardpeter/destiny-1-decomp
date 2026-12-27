# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_bonzo_dlc01\quest_bonzo_dlc01\bundle_b94fb2d7.es
#
# The blast: the bundle 0xb94fb2d7 (slice set 16; no name found for it). Written: the squads one
# run of the live capture shows change after the party enters slice 16, in that order: the fourth
# Fallen squad; the first two thrall squads of the first spawner; the third Fallen squad; the
# second dropship squad; the first and second Fallen squads; the first three thrall squads of the
# three other spawners (each its spawner's t00 to t02) and then the same with the _x suffix;
# Omnigul's squad. The plain squads are placed one after the other and the spawners' squads
# together by spawner (ours: the grouping is not observed). Omnigul's squad waits for the start
# trigger (pt_omnigul_start, declared with its volume; that it gates her is inferred from the
# name: in game this wait would stall if the trigger never fires); she is put in the filter
# of_omnigul_invulnerable with the hop-on ho_invulnerable on before she is placed, so she cannot
# be hurt (that the two rows are meant for this squad is read from their names); her laugh then
# plays, and the leave trigger (pt_omnigul_leave) takes her out with remove() (a tester report:
# she never left). Not written: the first, second and third Hive squads, the fifth and sixth
# Fallen squads, the first dropship squad, the spawners' other squads (t03 to t05), their effect
# objects and sequences, the hive announce sequence, the spawn object, the dropship paths and the
# kill volume: one run of the live capture does not show them change and what places them is not
# in the rows.

@activity_bundle(0xb94fb2d7)
trigger_volume tv_omnigul_start
player_trigger pt_omnigul_start bind(tv_omnigul_start)
trigger_volume tv_omnigul_leave
player_trigger pt_omnigul_leave bind(tv_omnigul_leave)
sequence seq_sfx_omnigul_laugh
object_filter of_omnigul_invulnerable
hop_on ho_invulnerable
squad sq_bonzo_blast_fallen04
objective obj_blast_dlc01
squad sq_bonzo_blast_fallen03
squad dropship_squad02
squad sq_bonzo_blast_fallen01
squad sq_bonzo_blast_fallen02
squad sq_omnigul
quest_bonzo_dlc01_thrall_base hive_crota_thrall_spawn
quest_bonzo_dlc01_thrall hive_crota_thrall_spawn_1
quest_bonzo_dlc01_thrall hive_crota_thrall_spawn_2
quest_bonzo_dlc01_thrall hive_crota_thrall_spawn_3

def arm_squad(sq):
    sq.set_objective(obj_blast_dlc01)

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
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

def begin_blast():
    sc_blast.wake()

# The order is the one run of the live capture shows; the grouping of the spawners' squads is ours.
script sc_blast():
    place_squads([sq_bonzo_blast_fallen04], [])
    hive_crota_thrall_spawn.place_all()
    place_squads([sq_bonzo_blast_fallen03], [])
    place_squads([dropship_squad02], [])
    place_squads([sq_bonzo_blast_fallen01], [])
    place_squads([sq_bonzo_blast_fallen02], [])
    hive_crota_thrall_spawn_1.place_main()
    hive_crota_thrall_spawn_2.place_main()
    hive_crota_thrall_spawn_3.place_main()
    hive_crota_thrall_spawn_1.place_x()
    hive_crota_thrall_spawn_2.place_x()
    hive_crota_thrall_spawn_3.place_x()
    pt_omnigul_start.reset()
    sleep_until(pt_omnigul_start.is_triggered())
    of_omnigul_invulnerable.clear()
    of_omnigul_invulnerable.add(sq_omnigul)
    ho_invulnerable.set_filter(of_omnigul_invulnerable)
    arm_squad(sq_omnigul)
    sq_omnigul.set_task("0x12D2AD5E")  # ours (name match)
    sq_omnigul.place()
    # The Witch (Omnigul) shows herself and leaves: the bundle names her laugh and a leave trigger, and testers
    # report she never left. remove() takes her out of the game without a death (no kill, no drop).
    seq_sfx_omnigul_laugh.start()
    pt_omnigul_leave.reset()
    sleep_until(pt_omnigul_leave.is_triggered())
    sq_omnigul.remove()
