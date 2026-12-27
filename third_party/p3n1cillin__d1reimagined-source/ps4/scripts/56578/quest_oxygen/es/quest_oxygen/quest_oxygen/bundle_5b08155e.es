# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\quest_oxygen\quest_oxygen\bundle_5b08155e.es
#
# A New Den (256). Phase and wave order are ours, inferred from 56578 names and slice membership.
# Fight the outer boss and then the gatehouse boss. The dropships and reinforcement prefabs are
# not scripted. The outer door (gate_outer_prox_door, a device): one run of the live capture opens
# it as the goto to the gatehouse is announced, right after the second wave's last squad report
# (capture). Ours: it opens as the second wave is placed, so that nothing that follows is behind a
# shut door (inferred).

@activity_bundle(0x5b08155e)
bool attack_done = false
device gate_outer_prox_door
squad boss
quest_oxygen_wave00 quest_encounter_wave00
quest_oxygen_wave01 quest_encounter_wave01
quest_oxygen_wave03 quest_encounter_wave03
quest_oxygen_squadwait cw_0

def arm_squad(sq):
    pass

# The wait on a squad (ours, see quest_oxygen_squadwait.esu): a squad named in a squads_dead() list has a wait instance; any other squad keeps the plain count.
def carry_mark(sq):
    if sq == boss:
        cw_0.mark()
    pass

def squad_gone(sq):
    if sq == boss:
        return cw_0.gone(boss, "boss", true, "a boss")
    return sq.alive_count() == 0

@startup()
script carry_clock():
    n = 0
    while true:
        sleep(1)
        held = false
        held = cw_0.observe(boss, "boss", true, "a boss") or held
        if held:
            n = n + 1
            if n >= 60:
                n = 0
                print("quest_oxygen: no squad report from the game yet in this world: waits hold")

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

def open_gate():
    gate_outer_prox_door.set_device_position(1)

def begin_attack():
    gate_outer_prox_door.set_device_position(0)
    sc_attack.wake()

script sc_attack():
    quest_encounter_wave00.place_all()
    sleep_until(quest_encounter_wave00.dead())
    quest_encounter_wave01.place_all()
    open_gate()
    sleep_until(quest_encounter_wave01.dead())
    quest_encounter_wave03.place_all()
    sleep_until(quest_encounter_wave03.dead())
    fight([boss], [])
    attack_done = true

def attack_cleared():
    return attack_done

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return boss.area_entered()
