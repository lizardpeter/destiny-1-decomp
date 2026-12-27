# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\raid_epiphany\raid_epiphany\raid_epiphany_control.es
#
# The Annihilator Totems: the encounter of control_phase, in bundle 1056764668
# (fnv1("raid_epiphany_control")). There is a Brand on either side, the Weaver's in the
# dark and the Unraveler's in the light. An orb holds it, and whoever passes the orb
# first has it. What a Brand does is the game's own effect: it lasts, somebody near its
# bearer can take it from him towards the end, and it leaves the one who had it with
# what he has to give back on the plate in the middle. The host puts it on whoever took
# it from the orb, hangs the orb out again when nobody has it any more, and counts what
# is given back. Ten stacks from either side light one of the gate's runes, and it takes
# ten of those.
#
# From the rows: the orbs, the filters and monitors, the squads with their places and
# tasks. From one run of the original (one run is an example): which statuses the
# filters name, what the client reports as somebody passes an orb, takes a Brand, loses
# it or gives a stack back, all the seconds and the numbers of the Hive, and that a rune
# waits for both sides, all open values. Not written, for that run did without them: the
# major Knights' spawners, no_aura_dark_monitor and no_aura_light_monitor, the effects
# ho_aura_dark, ho_aura_light and their plain appliers, and the monitors pm_aura_dark,
# pm_aura_light and pm_objective.

@activity_bundle(0x3EFCF2FC)
objective obj_main
@member_counts([{acolytes: 4}])
static_array<squad, 1> sq_light_acolytes
@member_counts([{acolytes: 4}])
static_array<squad, 1> sq_dark_acolytes
@member_counts([{wizard: 1}, {wizard: 1}])
static_array<squad, 2> sq_dark_mid_top
@member_counts({boomer_1: 1, boomer_2: 0})
squad sq_light_top
@member_counts({boomer_1: 1, boomer_2: 0})
squad sq_dark_top
squad sq_worshippers_1
squad sq_worshippers_2
raid_epiphany_hive_spawner light_spawner_thrall
raid_epiphany_hive_spawner light_spawner_knights
raid_epiphany_hive_spawner dark_spawner_thrall
raid_epiphany_hive_spawner dark_spawner_knights
object no_light_sphere
object no_dark_sphere
trigger_volume tv_trigger_light
trigger_volume tv_trigger_dark
trigger_group toggle_apply_light bind(tv_trigger_light)
trigger_group toggle_apply_dark bind(tv_trigger_dark)
trigger_volume tv_light_check
trigger_volume tv_dark_check
player_monitor pm_aura_light_check bind(tv_light_check)
player_monitor pm_aura_dark_check bind(tv_dark_check)
object_filter of_aura_light
object_filter of_aura_dark
object_filter of_aura_light_checker
object_filter of_aura_dark_checker
object_filter of_light_volume
object_filter of_dark_volume
object_filter of_exhaustion
hop_on ho_aura_light_applier_stacks
hop_on ho_aura_dark_applier_stacks
incident_listener passes_light
incident_listener passes_dark
incident_listener spent_light
incident_listener spent_dark
incident_listener given_back
incident_listener feed
raid_epiphany_chest chest_reward
int light_stacks = 0           # given back by those who had the light Brand
int dark_stacks = 0

@startup()
script ss_control():
    for squads in [sq_light_acolytes, sq_dark_acolytes, sq_dark_mid_top]:
        for sq in squads:
            sq.set_objective(obj_main)
    for sq in [sq_light_top, sq_dark_top, sq_worshippers_1, sq_worshippers_2]:
        sq.set_objective(obj_main)
    for spawner in [light_spawner_thrall, light_spawner_knights, dark_spawner_thrall, dark_spawner_knights]:
        spawner.hive_squad.set_objective(obj_main)
        spawner.hive_squad.activate_temperament("0x8F9E1CD5")
    of_aura_light_checker.add_status("0xAC490517")
    of_aura_dark_checker.add_status("0xF719DC19")
    pm_aura_light_check.set_filter(of_aura_light_checker)
    pm_aura_dark_check.set_filter(of_aura_dark_checker)
    for open_to in [of_light_volume, of_dark_volume]:
        open_to.add_all_players()
        open_to.leave_out_status("0x91365CEA")
    of_exhaustion.add_status("0x91365CEA")

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_light_top.area_entered()

# The Hive at their prayers, as the party finds them.
def raise():
    for sq in [sq_worshippers_1, sq_worshippers_2]:
        sq.set_task(10)
        sq.activate_temperament("0x46F89013")
        sq.place()
    no_light_sphere.create()
    no_dark_sphere.create()

# The door has shut behind the party.
def alarm():
    for sq in [sq_worshippers_1, sq_worshippers_2]:
        sq.activate_temperament("0x162A654A")

def begin():
    passes_light.listen_for("0xF2B08F14")
    passes_dark.listen_for("0xCE842FF6")
    spent_light.listen_for("0x79695732")
    spent_dark.listen_for("0x5D397E4A")
    given_back.listen_for("0xB95EF822")
    light_stacks = 0
    dark_stacks = 0
    toggle_apply_light.activate()
    toggle_apply_dark.activate()
    sc_light.wake()
    sc_dark.wake()
    sc_stacks.wake()
    sc_waves.wake()
    sc_thrall.wake()

# How many runes both sides have paid for.
def paid():
    if light_stacks < dark_stacks:
        return light_stacks / 10
    return dark_stacks / 10

def is_paying():
    return light_stacks + dark_stacks > 0

script sc_light():
    brand(no_light_sphere, passes_light, of_aura_light, ho_aura_light_applier_stacks, pm_aura_light_check)

script sc_dark():
    brand(no_dark_sphere, passes_dark, of_aura_dark, ho_aura_dark_applier_stacks, pm_aura_dark_check)

# One side's Brand, from the orb to somebody and back to the orb.
def brand(orb, passes, bearer, applier, bearers):
    while true:
        player = passes.next_player()
        while player == "":
            sleep(0.5)
            player = passes.next_player()
        bearer.add_player(player)
        applier.set_filter_once(bearer)
        sleep(1)
        orb.delete_object()
        sleep_until_timeout(bearers.test_any_inside(), 5)
        sleep_until(not bearers.test_any_inside(), 0.5)
        sleep(4)                               # open value
        applier.clear_filter()
        bearer.clear()
        while passes.next_player() != "":      # (whoever stood about where it was)
            pass
        orb.create()

# Who gives back is one of those who lost a Brand, and what he gives back is his side's.
script sc_stacks():
    who = ["", "", "", "", "", ""]
    light = [false, false, false, false, false, false]
    while true:
        sleep(0.5)
        player = spent_light.next_player()
        while player != "":
            i = slot(who, player)
            who[i] = player
            light[i] = true
            player = spent_light.next_player()
        player = spent_dark.next_player()
        while player != "":
            i = slot(who, player)
            who[i] = player
            light[i] = false
            player = spent_dark.next_player()
        player = given_back.next_player()
        while player != "":
            i = slot(who, player)
            if who[i] == player and light[i]:
                light_stacks = light_stacks + 1
            elif who[i] == player:
                dark_stacks = dark_stacks + 1
            elif light_stacks < dark_stacks:   # (the client did not say who: the side that is behind)
                light_stacks = light_stacks + 1
            else:
                dark_stacks = dark_stacks + 1
            player = given_back.next_player()

def slot(who, player):
    for i in range(0, 6):
        if who[i] == player:
            return i
    for i in range(0, 6):
        if who[i] == "":
            return i
    return 0

# Acolytes on both sides, made up for twice in thirty seconds, a Knight with a Boomer above either side, and from the second time on a Wizard
# over the middle, on this side and on that.
script sc_waves():
    sq_light_acolytes[0].set_task(8)
    sq_dark_acolytes[0].set_task(0)
    sq_light_top.set_task(9)
    sq_dark_top.set_task(5)
    sq_dark_mid_top[0].set_task(6)
    sq_dark_mid_top[1].set_task(7)
    sleep(9.5)
    times = 0
    while true:
        sq_light_acolytes[0].respawn()
        sq_dark_acolytes[0].respawn()
        if times > 0:
            sq_dark_mid_top[(times + 1) % 2].respawn()
        sleep(10)
        sq_light_acolytes[0].respawn()
        sq_dark_acolytes[0].respawn()
        sleep(10)
        sq_light_top.respawn()
        sq_dark_top.respawn()
        sleep(9.5)
        times = times + 1

# Thrall out of the middle, for one side and then for the other; Knights with them from the seventh time on.
script sc_thrall():
    dark_spawner_thrall.hive_squad.set_task(1)
    dark_spawner_knights.hive_squad.set_task(2)
    light_spawner_thrall.hive_squad.set_task(4)
    light_spawner_knights.hive_squad.set_task(3)
    sleep(10)
    times = 0
    while true:
        dark_spawner_thrall.keep(3)
        if times >= 6:
            dark_spawner_knights.keep(1)
        sleep(8)
        light_spawner_thrall.keep(3)
        if times >= 6:
            light_spawner_knights.keep(1)
        sleep(8)
        times = times + 1

# The last rune burns: the Brands go, and some seconds later whoever of the Hive is left.
def finish():
    for part in [sc_light, sc_dark, sc_stacks, sc_waves, sc_thrall]:
        part.kill()
    feed.announce("0xD6E8DC6B")                # the Brands' own effects listen for it
    feed.announce("0x53DCF8F4")                # "The Warpriest deems you worthy"
    chest_reward.reveal()
    sc_over.wake()

script sc_over():
    sleep(4)
    ho_aura_light_applier_stacks.clear_filter()
    ho_aura_dark_applier_stacks.clear_filter()
    toggle_apply_light.deactivate()
    toggle_apply_dark.deactivate()
    no_light_sphere.delete_object()
    no_dark_sphere.delete_object()
    for spawner in [light_spawner_thrall, light_spawner_knights, dark_spawner_thrall, dark_spawner_knights]:
        spawner.stop()
        spawner.hive_squad.kill()
    for squads in [sq_light_acolytes, sq_dark_acolytes, sq_dark_mid_top]:
        for sq in squads:
            sq.kill()
    for sq in [sq_light_top, sq_dark_top, sq_worshippers_1, sq_worshippers_2]:
        sq.kill()
    sleep(3)
    feed.announce("0xD6E8DC6B")
