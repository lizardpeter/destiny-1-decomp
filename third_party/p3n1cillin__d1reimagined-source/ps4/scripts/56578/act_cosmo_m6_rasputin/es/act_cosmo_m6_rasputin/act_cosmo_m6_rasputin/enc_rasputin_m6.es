# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_cosmo_m6_rasputin\act_cosmo_m6_rasputin\enc_rasputin_m6.es
#
# The boss: the bundle enc_rasputin_m6 (slice set 136). Written: the boss, which is the two
# wizards one run of the live capture serves (sq_omnigul, member __wizard, and sq_omnigul_watch).
# Not written: the minion waves (sq_minions_*, sq_ogre_minions_*), the enforcers
# (sq_rasputin_enforcer01 and 02), the spawn objects, the invulnerability hop-on and filter
# (ho_invulnerable, of_omnigul_invulnerable), the laugh and announce sequences and the vestige
# prefab: one run of the live capture does not serve them, and when the boss is hurt or the
# minions come is not in the rows.

@activity_bundle("enc_rasputin_m6")
bool boss_done = false
squad_member sq_omnigul__wizard
squad sq_omnigul
squad sq_omnigul_watch
object o_door_minions02
object o_door_minions01
act_cosmo_m6_rasputin_squadwait cw_0
act_cosmo_m6_rasputin_squadwait cw_1

def arm_squad(sq):
    pass

# The wait on a squad (ours, see act_cosmo_m6_rasputin_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_omnigul:
        cw_0.mark()
    if sq == sq_omnigul_watch:
        cw_1.mark()
    pass

def squad_gone(sq):
    if sq == sq_omnigul:
        return cw_0.gone(sq_omnigul, "sq_omnigul", true, "in the last fight of this world, before its end")
    if sq == sq_omnigul_watch:
        return cw_1.gone(sq_omnigul_watch, "sq_omnigul_watch", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_omnigul, "sq_omnigul", true, "in the last fight of this world, before its end") or held
        held = cw_1.observe(sq_omnigul_watch, "sq_omnigul_watch", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("act_cosmo_m6_rasputin: no squad report from the game yet in this world: waits hold")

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

# stand-in (ours): opened when the area's objective starts; the trigger is not in the rows
def open_doors():
    o_door_minions02.create()
    o_door_minions02.set_device_position(1)
    o_door_minions01.create()
    o_door_minions01.set_device_position(1)

def begin_boss():
    sc_boss.wake()

script sc_boss():
    fight([sq_omnigul, sq_omnigul_watch], [])
    boss_done = true

def boss_cleared():
    return boss_done
