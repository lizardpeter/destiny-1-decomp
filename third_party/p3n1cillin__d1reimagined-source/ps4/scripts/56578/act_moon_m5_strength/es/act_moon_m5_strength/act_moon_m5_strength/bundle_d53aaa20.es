# SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
# SPDX-License-Identifier: GPL-2.0-or-later
#
# es\act_moon_m5_strength\act_moon_m5_strength\bundle_d53aaa20.es
#
# The chamber: the bundle 0xd53aaa20 (slice set 88; no name found for it). Written: the four gate
# objects (o_gate_rush, o_gate_intro, o_gate_selection, o_gate_swords) with their moves, the dark
# ritual squad (sq_dark_ritual) and the anomaly prefab (specops_moon_anomaly: o_darkness,
# o_traveler_shard, o_wizard_aura, its wizard-cast filter and hop-on), the waves (the exploders,
# knights and troopers of a and b, the minibosses, the thrall miniboss and the last troopers) with
# the announce sequences, the ogre's roar, the Void hop-on's filter clearing, the strength music
# and its switch masks, and the leftover troopers' kill. Every squad is placed on a task of the
# bundle's one AI objective: which task goes with which squad is one capture-timed run's reading
# (the tasks themselves are the export's; open). Device positions: 1 opens a gate, 0 shuts it; the
# value is the one other missions' devices are read with, not read from these rows. Not written:
# sq_thrall, sq_thrall_intro, sq_thrall_exploders_a2 and _b3, sq_minibosses_tier2, the lasers,
# ghosts and the damage void, the hazard filter, the action points and the squad groups: nothing
# says what places them. Which of the squads of the waves the client reports and how is not known
# here.

@activity_bundle(0xd53aaa20)
bool never_sq_knights_a = false
bool placed_sq_knights_a = false
bool never_sq_troopers_a = false
bool placed_sq_troopers_a = false
bool never_sq_knights_b = false
bool placed_sq_knights_b = false
bool never_sq_troopers_b = false
bool placed_sq_troopers_b = false
bool first_wave_done = false
bool waves_complete = false
bool ritual_started = false
bool wizards_gone = false
object o_gate_rush
object o_gate_intro
object o_gate_selection
object o_gate_swords
objective obj_strength_ch1
squad sq_dark_ritual
squad sq_thrall_exploders_a1
squad sq_knights_a
squad sq_troopers_a
squad sq_thrall_exploders_b1
squad sq_thrall_exploders_b2
squad sq_knights_b
squad sq_troopers_b
squad sq_minibosses
squad sq_thrall_miniboss
squad sq_troopers_c
trigger_volume tv_gate
player_trigger pt_gate bind(tv_gate)
sequence seq_wave_announce1
sequence seq_wave_announce3
sequence seq_ogreroar_close
hop_on ho_void_t01
act_moon_m5_strength_anomaly specops_moon_anomaly
encounter_handle bundle_f385d0ca
int gen_sq_knights_a = 0
int gen_sq_troopers_a = 0
int gen_sq_knights_b = 0
int gen_sq_troopers_b = 0

def arm_squad(sq):
    sq.set_objective(obj_strength_ch1)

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

def open_rush_gate():
    o_gate_rush.set_device_position(1)

def begin_ritual():
    sc_ritual.wake()

# Called as the strength phase starts (and again when a hard wipe starts it over): no wave squad is placed any more, so no carry-on clock runs for it.
def reset_waves():
    never_sq_knights_a = false
    gen_sq_knights_a = gen_sq_knights_a + 1
    placed_sq_knights_a = false
    never_sq_troopers_a = false
    gen_sq_troopers_a = gen_sq_troopers_a + 1
    placed_sq_troopers_a = false
    never_sq_knights_b = false
    gen_sq_knights_b = gen_sq_knights_b + 1
    placed_sq_knights_b = false
    never_sq_troopers_b = false
    gen_sq_troopers_b = gen_sq_troopers_b + 1
    placed_sq_troopers_b = false

def begin_waves():
    sc_waves.wake()

def begin_shard():
    sc_shard.wake()

def first_wave_cleared():
    return first_wave_done

def wizards_down():
    return wizards_gone

def all_waves_done():
    return waves_complete

def place_on_task(sq, task):
    sq.set_objective(obj_strength_ch1)
    sq.set_task(task)
    sq.place()

# A wave squad placed on its task is waited on until the client has reported it alive and it has fallen. A squad's alive_count() and its raw
# count (count_at_firing_area()) both answer the roster it was seeded with until a client report replaces it, so neither says the client ever
# reported it: was_reported_alive() does (a count above 0 for this placement; true for good once it was). A squad has fallen when credited kills
# took its alive_count() to 0, or when the client's raw count reads 0, and either has held for 3 s (a squad that spawns in stages dips to 0;
# the host's alive_count() also follows the client's report, so a 0 alone cannot be told from a kill and both wait out the hold). A squad the
# client has not reported alive 180 s after its placement (never reported, or reported only at 0) is carried on, with a script line naming it;
# once it was reported alive the wait has no cap. The watcher below is woken at the squad's placement and sets never_<squad>.
# sleep_until_dead_<squad>() returns 0 when its count held at 0, 1 when credited kills held alive_count() at 0 while the raw count was above 0, 2 when it was never reported alive in time;
# the caller writes the script line, so the line names the squad.
def wave_fell(sq):
    return sq.was_reported_alive() and (sq.alive_count() == 0 or sq.count_at_firing_area() == 0)

script watch_never_sq_knights_a():
    while true:
        sleep_until(placed_sq_knights_a)
        mine = gen_sq_knights_a
        waited = 0
        while placed_sq_knights_a and gen_sq_knights_a == mine and waited < 180 and not sq_knights_a.was_reported_alive():
            sleep(5)  # open value (ours): the step the 180 s are counted in (a re-placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_knights_a and gen_sq_knights_a == mine and waited >= 180 and not sq_knights_a.was_reported_alive():
            never_sq_knights_a = true
        sleep_until(gen_sq_knights_a != mine)

def sleep_until_dead_sq_knights_a():
    while true:
        sleep_until(wave_fell(sq_knights_a) or (never_sq_knights_a and not sq_knights_a.was_reported_alive()))
        if not sq_knights_a.was_reported_alive():
            return 2
        sleep_until_timeout(not wave_fell(sq_knights_a), 3)
        if wave_fell(sq_knights_a):
            if sq_knights_a.count_at_firing_area() > 0:
                return 1
            return 0

script watch_never_sq_troopers_a():
    while true:
        sleep_until(placed_sq_troopers_a)
        mine = gen_sq_troopers_a
        waited = 0
        while placed_sq_troopers_a and gen_sq_troopers_a == mine and waited < 180 and not sq_troopers_a.was_reported_alive():
            sleep(5)  # open value (ours): the step the 180 s are counted in (a re-placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_troopers_a and gen_sq_troopers_a == mine and waited >= 180 and not sq_troopers_a.was_reported_alive():
            never_sq_troopers_a = true
        sleep_until(gen_sq_troopers_a != mine)

def sleep_until_dead_sq_troopers_a():
    while true:
        sleep_until(wave_fell(sq_troopers_a) or (never_sq_troopers_a and not sq_troopers_a.was_reported_alive()))
        if not sq_troopers_a.was_reported_alive():
            return 2
        sleep_until_timeout(not wave_fell(sq_troopers_a), 3)
        if wave_fell(sq_troopers_a):
            if sq_troopers_a.count_at_firing_area() > 0:
                return 1
            return 0

script watch_never_sq_knights_b():
    while true:
        sleep_until(placed_sq_knights_b)
        mine = gen_sq_knights_b
        waited = 0
        while placed_sq_knights_b and gen_sq_knights_b == mine and waited < 180 and not sq_knights_b.was_reported_alive():
            sleep(5)  # open value (ours): the step the 180 s are counted in (a re-placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_knights_b and gen_sq_knights_b == mine and waited >= 180 and not sq_knights_b.was_reported_alive():
            never_sq_knights_b = true
        sleep_until(gen_sq_knights_b != mine)

def sleep_until_dead_sq_knights_b():
    while true:
        sleep_until(wave_fell(sq_knights_b) or (never_sq_knights_b and not sq_knights_b.was_reported_alive()))
        if not sq_knights_b.was_reported_alive():
            return 2
        sleep_until_timeout(not wave_fell(sq_knights_b), 3)
        if wave_fell(sq_knights_b):
            if sq_knights_b.count_at_firing_area() > 0:
                return 1
            return 0

script watch_never_sq_troopers_b():
    while true:
        sleep_until(placed_sq_troopers_b)
        mine = gen_sq_troopers_b
        waited = 0
        while placed_sq_troopers_b and gen_sq_troopers_b == mine and waited < 180 and not sq_troopers_b.was_reported_alive():
            sleep(5)  # open value (ours): the step the 180 s are counted in (a re-placement wakes the thread, so a step never delays a restart)
            waited = waited + 5
        if placed_sq_troopers_b and gen_sq_troopers_b == mine and waited >= 180 and not sq_troopers_b.was_reported_alive():
            never_sq_troopers_b = true
        sleep_until(gen_sq_troopers_b != mine)

def sleep_until_dead_sq_troopers_b():
    while true:
        sleep_until(wave_fell(sq_troopers_b) or (never_sq_troopers_b and not sq_troopers_b.was_reported_alive()))
        if not sq_troopers_b.was_reported_alive():
            return 2
        sleep_until_timeout(not wave_fell(sq_troopers_b), 3)
        if wave_fell(sq_troopers_b):
            if sq_troopers_b.count_at_firing_area() > 0:
                return 1
            return 0

# The ogre squad is the wave's boss: the mission must not go on without it. It is waited on until the client has reported it alive
# (was_reported_alive(); no cap: a boss that is never reported is waited on for ever, and the log names it every 60 s) and then until it has fallen (no cap either).
# It counts as fallen only once its count has read 0 for 3 s without a break after it was reported alive (stand-in, ours: a one-tick
# 0 between two readings above 0 is not a death, and no kill incident is waited on); a count above 0 in that time starts the wait again.
def sleep_until_boss_dead(sq):
    while not sq.was_reported_alive():
        sleep_until_timeout(sq.was_reported_alive(), 60)
        if not sq.was_reported_alive():
            print("chamber: sq_minibosses (the ogre) has not been reported alive yet, waiting for it (no cap)")
    print("chamber: sq_minibosses (the ogre) was reported alive, waiting for it to fall")
    while true:
        sleep_until(sq.alive_count() == 0)
        print("chamber: sq_minibosses (the ogre) count reads 0, checking it stays at 0 for 3 s")
        sleep_until_timeout(sq.alive_count() > 0, 3)
        if sq.alive_count() == 0:
            break
        print("chamber: sq_minibosses (the ogre) count read above 0 again, still waiting for it to fall")
    print("chamber: sq_minibosses (the ogre) has fallen (count at 0 for 3 s)")

# The four gates exist from the start. The rush gate opens on the approach's cave fight (the approach's script calls open_rush_gate()),
# not on a player coming near: the position value 1 is the one the other missions' gates are sent (read from a different mission's
# device, not from these rows). Stand-in (ours): it also opens when the ritual starts, so a party is never shut out of the chamber.
@startup()
script sc_chamber_main():
    o_gate_rush.create()
    o_gate_intro.create()
    o_gate_selection.create()
    o_gate_swords.create()
    sq_dark_ritual.set_objective(obj_strength_ch1)
    sleep_until(ritual_started)
    open_rush_gate()

# The strength music starts when the party passes the gate and steps up with the ritual and the waves (the waves' steps are in sc_waves).
@startup()
script sc_strength_music():
    sleep_until(pt_gate.is_triggered())
    sleep(1)  # open value: from one capture run
    bundle_f385d0ca.strength_music_start()
    bundle_f385d0ca.strength_music_mask(1)
    sleep(2)  # open value: from one capture run
    bundle_f385d0ca.strength_line()
    sleep_until(sq_dark_ritual.alive_count() > 0)
    sleep(1)  # open value: from one capture run
    bundle_f385d0ca.strength_music_mask(3)
    sleep_until(specops_moon_anomaly.o_darkness.get_device_position() >= 0.5)
    sleep(1)  # open value: from one capture run
    bundle_f385d0ca.strength_music_mask(7)

# The three wizards cast on the shard; the first to fall breaks the casting. A squad's alive_count() is capped by the kill incidents the
# host credited (a count the client reports dropping does not lower it by itself), so with fewer incidents than members it never reaches 0:
# the wizards' fall is also read from the client's own raw count (count_at_firing_area(), the report alive_count() starts from). Stand-in
# (ours): the raw count at 0 after it was seen at the full number means the wizards are gone, whether or not enough kills were credited.
script sc_ritual():
    ritual_started = true
    wizards_gone = false  # a retry after a wipe starts the ritual again: the wizards must be seen and fall again
    sleep(6)  # open value: from one capture run
    place_on_task(sq_dark_ritual, "0xE3CC09AD")  # which task is the wizards' is from one capture run
    sleep(1)  # open value: from one capture run
    specops_moon_anomaly.arm()
    specops_moon_anomaly.cast_by(sq_dark_ritual)
    o_gate_intro.set_device_position(1)
    sleep_until(sq_dark_ritual.alive_count() >= 3)
    sleep_until(sq_dark_ritual.alive_count() < 3 or sq_dark_ritual.count_at_firing_area() < 3)
    specops_moon_anomaly.set_position(0.5)  # extrapolated value (see the anomaly class)
    specops_moon_anomaly.break_cast()
    while not wizards_gone:  # nothing else waits on this: the phase takes the kill objective OR this flag
        sleep_until(wave_fell(sq_dark_ritual))
        sleep_until_timeout(not wave_fell(sq_dark_ritual), 3)
        wizards_gone = wave_fell(sq_dark_ritual)
    print("chamber: the wizards were seen standing and are gone, the waves may start")

# The waves, in the order and with the gate moves one capture-timed run shows; the pauses are open values, the waits on a squad's death
# are not. Gate position 0 shuts a gate, 1 opens it (the same extrapolation as above).
script sc_waves():
    o_gate_intro.set_device_position(0)
    pt_gate.reset()
    sleep(7)  # open value: from one capture run
    place_on_task(sq_thrall_exploders_a1, "0x8FC74ADA")
    o_gate_selection.set_device_position(1)
    seq_wave_announce1.start()
    bundle_f385d0ca.strength_music_mask(15)
    sleep(8)  # open value: from one capture run
    never_sq_knights_a = false
    gen_sq_knights_a = gen_sq_knights_a + 1
    placed_sq_knights_a = true
    place_on_task(sq_knights_a, "0xBB715615")
    watch_never_sq_knights_a.wake()
    never_sq_troopers_a = false
    gen_sq_troopers_a = gen_sq_troopers_a + 1
    placed_sq_troopers_a = true
    place_on_task(sq_troopers_a, "0x7E57303C")
    watch_never_sq_troopers_a.wake()
    sleep(9)  # open value: from one capture run
    sq_troopers_a.set_task("0x263BE300")
    sq_knights_a.set_task("0x263BE300")  # with them, so none is left out of reach (ours)
    print("chamber: waiting for sq_knights_a to be reported alive and then fall (credited kills, or its count at 0 for 3 s); no cap once it is reported alive, carried on if the client has not reported it alive 180 s after its placement")
    dead_sq_knights_a = sleep_until_dead_sq_knights_a()
    if dead_sq_knights_a == 0:
        print("chamber: sq_knights_a released by its count at 0 (held for 3 s)")
    if dead_sq_knights_a == 1:
        print("chamber: sq_knights_a released by credited kills (its alive count held at 0 while the client's count was above 0)")
    if dead_sq_knights_a == 2:
        print("chamber: the client never reported sq_knights_a alive within 180 s of placing it, carrying on")
    print("chamber: waiting for sq_troopers_a to be reported alive and then fall (credited kills, or its count at 0 for 3 s); no cap once it is reported alive, carried on if the client has not reported it alive 180 s after its placement")
    dead_sq_troopers_a = sleep_until_dead_sq_troopers_a()
    if dead_sq_troopers_a == 0:
        print("chamber: sq_troopers_a released by its count at 0 (held for 3 s)")
    if dead_sq_troopers_a == 1:
        print("chamber: sq_troopers_a released by credited kills (its alive count held at 0 while the client's count was above 0)")
    if dead_sq_troopers_a == 2:
        print("chamber: the client never reported sq_troopers_a alive within 180 s of placing it, carrying on")
    first_wave_done = true
    sleep(1)  # open value: from one capture run
    place_on_task(sq_thrall_exploders_b1, "0x8FC74ADA")
    sleep(5)  # open value: from one capture run
    place_on_task(sq_thrall_exploders_b2, "0x8FC74ADA")
    o_gate_intro.set_device_position(1)
    seq_wave_announce3.start()
    bundle_f385d0ca.strength_music_mask(31)
    sleep(5)  # open value: from one capture run
    never_sq_knights_b = false
    gen_sq_knights_b = gen_sq_knights_b + 1
    placed_sq_knights_b = true
    place_on_task(sq_knights_b, "0x8FC74ADA")
    watch_never_sq_knights_b.wake()
    never_sq_troopers_b = false
    gen_sq_troopers_b = gen_sq_troopers_b + 1
    placed_sq_troopers_b = true
    place_on_task(sq_troopers_b, "0x6F64E317")
    watch_never_sq_troopers_b.wake()
    sleep(9)  # open value: ours (wave a's pause)
    sq_troopers_b.set_task("0xEF8C8A0E")  # the second wave is retasked as the first is, by the clock, so it enters the room without the party walking to it
    sq_knights_b.set_task("0xEF8C8A0E")
    print("chamber: waiting for sq_knights_b to be reported alive and then fall (credited kills, or its count at 0 for 3 s); no cap once it is reported alive, carried on if the client has not reported it alive 180 s after its placement")
    dead_sq_knights_b = sleep_until_dead_sq_knights_b()
    if dead_sq_knights_b == 0:
        print("chamber: sq_knights_b released by its count at 0 (held for 3 s)")
    if dead_sq_knights_b == 1:
        print("chamber: sq_knights_b released by credited kills (its alive count held at 0 while the client's count was above 0)")
    if dead_sq_knights_b == 2:
        print("chamber: the client never reported sq_knights_b alive within 180 s of placing it, carrying on")
    print("chamber: waiting for sq_troopers_b to be reported alive and then fall (credited kills, or its count at 0 for 3 s); no cap once it is reported alive, carried on if the client has not reported it alive 180 s after its placement")
    dead_sq_troopers_b = sleep_until_dead_sq_troopers_b()
    if dead_sq_troopers_b == 0:
        print("chamber: sq_troopers_b released by its count at 0 (held for 3 s)")
    if dead_sq_troopers_b == 1:
        print("chamber: sq_troopers_b released by credited kills (its alive count held at 0 while the client's count was above 0)")
    if dead_sq_troopers_b == 2:
        print("chamber: the client never reported sq_troopers_b alive within 180 s of placing it, carrying on")
    sleep(9)  # open value: from one capture run
    seq_ogreroar_close.start()
    sleep(1)  # open value: from one capture run
    place_on_task(sq_minibosses, "0x9FB5090E")
    o_gate_swords.set_device_position(1)
    bundle_f385d0ca.strength_music_mask(63)
    sleep(1)  # open value: from one capture run
    place_on_task(sq_thrall_miniboss, "0x8FC74ADA")
    sleep(1)  # open value: from one capture run
    place_on_task(sq_troopers_c, "0xB0A871C3")
    sleep_until_boss_dead(sq_minibosses)
    sleep(1)  # open value: from one capture run
    sq_troopers_c.kill()
    ho_void_t01.clear_filter()
    bundle_f385d0ca.strength_music_mask(127)
    waves_complete = true

# The end of the ritual: the anomaly rises, then the aura, the shard and the darkness are taken away.
script sc_shard():
    sleep(1)  # open value: from one capture run
    specops_moon_anomaly.set_position(1)  # extrapolated value (see the anomaly class)
    sleep(5)  # open value: from one capture run
    specops_moon_anomaly.o_wizard_aura.delete_object()
    sleep(7)  # open value: from one capture run
    specops_moon_anomaly.o_traveler_shard.delete_object()
    sleep(11)  # open value: from one capture run
    specops_moon_anomaly.o_darkness.delete_object()

# The host makes a bundle active only for a slice set the client is in: this one answers that the party is here.
def entered():
    return sq_dark_ritual.area_entered()
