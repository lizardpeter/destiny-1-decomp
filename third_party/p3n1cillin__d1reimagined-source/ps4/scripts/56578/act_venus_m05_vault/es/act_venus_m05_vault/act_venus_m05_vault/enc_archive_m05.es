# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_venus_m05_vault\act_venus_m05_vault\enc_archive_m05.es
#
# The Archive's interior: the encounter of phase_archive_objective01, in the bundle
# enc_archive_m05 (slice set 0). The two downstairs squads and the shanks, the upper sniper, the
# vault's two anchors (one with a captain) and the back squad, with the archive and back volumes.
# Authored from the row names; the order is ours (the rows say neither). Not written: the candy
# objects (explosive), the 33 firing areas and their influencers, the squad groups (the rows list
# no children), the back volumes' use (pt_back_mc01, pt_back_mc02) and the bundle's AI objective.

@activity_bundle("enc_archive_m05")
bool fight_done = false
trigger_volume tv_archive01
player_trigger pt_archive01 bind(tv_archive01)
squad sq_downstairs_shanks
squad sq_downstairs01
squad sq_downstairs02
objective obj_archive_amb1
squad sq_upper_sniper
squad sq_anchor_vault01
squad sq_anchor_vault02
squad sq_back_mc
act_venus_m05_vault_squadwait cw_0
act_venus_m05_vault_squadwait cw_1
act_venus_m05_vault_squadwait cw_2
act_venus_m05_vault_squadwait cw_3
act_venus_m05_vault_squadwait cw_4
act_venus_m05_vault_squadwait cw_5

def arm_squad(sq):
    sq.set_objective(obj_archive_amb1)

# The wait on a squad (ours, see act_venus_m05_vault_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_downstairs_shanks:
        cw_0.mark()
    if sq == sq_downstairs01:
        cw_1.mark()
    if sq == sq_downstairs02:
        cw_2.mark()
    if sq == sq_anchor_vault01:
        cw_3.mark()
    if sq == sq_anchor_vault02:
        cw_4.mark()
    if sq == sq_back_mc:
        cw_5.mark()
    pass

def squad_gone(sq):
    if sq == sq_downstairs_shanks:
        return cw_0.gone(sq_downstairs_shanks, "sq_downstairs_shanks", false, "")
    if sq == sq_downstairs01:
        return cw_1.gone(sq_downstairs01, "sq_downstairs01", false, "")
    if sq == sq_downstairs02:
        return cw_2.gone(sq_downstairs02, "sq_downstairs02", false, "")
    if sq == sq_anchor_vault01:
        return cw_3.gone(sq_anchor_vault01, "sq_anchor_vault01", false, "")
    if sq == sq_anchor_vault02:
        return cw_4.gone(sq_anchor_vault02, "sq_anchor_vault02", false, "")
    if sq == sq_back_mc:
        return cw_5.gone(sq_back_mc, "sq_back_mc", false, "")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_downstairs_shanks, "sq_downstairs_shanks", false, "") or held
        held = cw_1.observe(sq_downstairs01, "sq_downstairs01", false, "") or held
        held = cw_2.observe(sq_downstairs02, "sq_downstairs02", false, "") or held
        held = cw_3.observe(sq_anchor_vault01, "sq_anchor_vault01", false, "") or held
        held = cw_4.observe(sq_anchor_vault02, "sq_anchor_vault02", false, "") or held
        held = cw_5.observe(sq_back_mc, "sq_back_mc", false, "") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_venus_m05_vault: no squad report from the game yet in this world: waits hold")

def place_group(squads):
    for sq in squads:
        arm_squad(sq)
        carry_mark(sq)
        sq.place()

def place_arrays(groups):
    for group in groups:
        for sq in group:
            arm_squad(sq)
            carry_mark(sq)
            sq.place()

def place_squads(squads, groups):
    place_group(squads)
    place_arrays(groups)

def group_dead(squads):
    ok = true
    for sq in squads:
        if not squad_gone(sq):
            ok = false
    return ok

def arrays_dead(groups):
    ok = true
    for group in groups:
        for sq in group:
            if not squad_gone(sq):
                ok = false
    return ok

def squads_dead(squads, groups):
    a = group_dead(squads)
    b = arrays_dead(groups)
    return a and b

# Place a group (single squads and arrays of squads) and wait for it to be dead.
def fight(squads, groups):
    place_squads(squads, groups)
    sleep_until(squads_dead(squads, groups))

# A boss killed before it is seen standing must not hang the phase: wait
# briefly for it to stand, then for it to fall.
def wait_fall(boss):
    sleep_until_timeout(boss.is_alive(), 30)  # open value: ours
    sleep_until(not boss.is_alive())

def begin_fight():
    sc_fight.wake()

# The downstairs squads when the party is in the archive, then the upper sniper,
# the vault's anchors and the back squad. Our stand-in: the sniper still spawns,
# but an inaccessible sniper does not hold the objective.
script sc_fight():
    pt_archive01.reset()
    sleep_until(pt_archive01.is_triggered())
    place_squads([sq_downstairs01, sq_downstairs02], [])
    arm_squad(sq_downstairs_shanks)
    sq_downstairs_shanks.set_task("0xDD2300F0")  # ours (name match)
    carry_mark(sq_downstairs_shanks)
    sq_downstairs_shanks.place()
    sleep_until(squads_dead([sq_downstairs_shanks, sq_downstairs01, sq_downstairs02], []))
    place_squads([sq_upper_sniper], [])
    fight([sq_anchor_vault01, sq_anchor_vault02, sq_back_mc], [])
    fight_done = true

def cleared():
    return fight_done
