# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_bonzo_dlc01\quest_bonzo_dlc01\bundle_02136f70.es
#
# The grotto: the bundle 0x02136f70 (slice set 120; no name found for it). The boss's entrance
# follows the one recording of the original (Xbox 360, build 51539): a player in the middle of the
# room, where he will stand (pt_intro: its volume is centred on his place), takes the jump away
# from everyone in the room (ho_grounded, which goes on whoever of_grounded names; kept to the
# volume tv_grounded is ours), the four teleport points go, three seconds later his spawn effect
# shows and a second after that he stands; the hall thrall and the shooters come 10.5 s after him
# and the lake thrall 40 s after those. With him dead the others are taken away and the jump comes
# back. Ours: a party that stays out of the middle for 180 s meets him all the same. Not written:
# the two boomer squads (never placed in that recording), the 28 cloud trap placements and the
# kill volumes.

@activity_bundle(0x02136f70)
bool boss_up = false
bool fight_done = false
trigger_volume tv_intro
player_trigger pt_intro bind(tv_intro)
trigger_volume tv_grounded
player_trigger pt_grounded bind(tv_grounded)
object grotto_tp_source
object grotto_tp_dest01
object grotto_tp_dest02
object grotto_tp_dest03
object o_wizard_spawn
hop_on ho_grounded
object_filter of_grounded
squad sq_knight_boss
objective obj_bonzo
squad sq_hall_thrall
squad sq_shooters
squad sq_lake_thrall
quest_bonzo_dlc01_squadwait cw_0

def arm_squad(sq):
    sq.set_objective(obj_bonzo)

# The wait on a squad (ours, see quest_bonzo_dlc01_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == sq_knight_boss:
        cw_0.mark()
    pass

def squad_gone(sq):
    if sq == sq_knight_boss:
        return cw_0.gone(sq_knight_boss, "sq_knight_boss", true, "in the last fight of this world, before its end")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(sq_knight_boss, "sq_knight_boss", true, "in the last fight of this world, before its end") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_bonzo_dlc01: no squad report from the game yet in this world: waits hold")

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

def begin_grotto():
    sc_grotto.wake()

script sc_grotto():
    pt_intro.reset()
    for point in [grotto_tp_source, grotto_tp_dest01, grotto_tp_dest02, grotto_tp_dest03]:
        point.create()
    pt_grounded.reset()
    sleep_until_timeout(pt_grounded.is_triggered() or pt_intro.is_triggered(), 180)  # open value: ours
    sleep_until_timeout(pt_intro.is_triggered(), 180)  # open value: ours
    of_grounded.clear()
    of_grounded.add_all_players()
    of_grounded.keep_in(tv_grounded)  # ours: only who is in the room, so that nobody outside loses the jump the way in may need
    ho_grounded.set_filter(of_grounded)
    for point in [grotto_tp_source, grotto_tp_dest01, grotto_tp_dest02, grotto_tp_dest03]:
        point.delete_object()
    sleep(3)  # one recording
    o_wizard_spawn.snap_device_position(0.1)
    o_wizard_spawn.create()
    sc_spawn_effect.wake()
    sleep(1)  # one recording
    place_squads([sq_knight_boss], [])
    boss_up = true
    sleep_until_timeout(fight_done, 10.5)  # one recording
    if not fight_done:
        place_squads([sq_hall_thrall, sq_shooters], [])
    sleep_until_timeout(fight_done, 40)  # one recording
    if not fight_done:
        place_squads([sq_lake_thrall], [])

def begin_fight():
    sc_fight.wake()

script sc_fight():
    sleep_until(boss_up)
    sleep_until(squads_dead([sq_knight_boss], []))
    fight_done = true
    for sq in [sq_hall_thrall, sq_shooters, sq_lake_thrall]:
        sq.remove()
    of_grounded.clear()
    ho_grounded.clear_filter()

def fight_cleared():
    return fight_done

script sc_spawn_effect():
    sleep(16.4)  # one recording
    o_wizard_spawn.set_device_position(1)
