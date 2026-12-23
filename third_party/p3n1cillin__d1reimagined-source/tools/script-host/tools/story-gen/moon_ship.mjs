// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
// The Moon's shared script helpers (ours): every cutter and dropship of the four Moon worlds flies through the two script helpers below, and the
// trip is data: the pilot, the path set, the ability it is given and how many hops it takes. The abilities, hop counts and the order of the
// steps of a trip are the 56578 reference's; the helpers, their names and the way a world calls them are ours. A scan or a wave table goes through
// timeline(): the waits and the lines are the reference's, the renderer is ours.

// The ability names a cutter is given (the reference's, for the Lower Citadel's, the Hellmouth's and Chamber of Night's cutters).
export const CUTTER_IN = "enter_1";
export const CUTTER_OUT = "exit_1";

// An open value (ours): the longest a world waits on a ship that has been sent away, counted from the moment it was sent. The reference waits
// on the ship with no cap; a ship's squad is a transport squad the shared squad wait does not hold, so a host that never senses it would hold
// the mission for ever. A cutter or dropship needs well under a minute to fly its exit path, so 120 s cannot release before it has gone.
export const SHIP_CAP = 120;

// What a flight does to the command script: inbound, the path is snapped to, the ability is given, every hop but the last is a hop that does not
// wait and the last waits, the doors open (a dropship; the cutters have none), the pilot is placed and sent; outbound, the doors shut, the pilot
// heads for the path's first point and takes its ability.
export const SHIP_RUNTIME = `def ship_in(pilot, path, ability, hops, doors):
    __cs.clear()
    __cs.snap_to(path, 0)
    __cs.ability("dropship", ability)
    for hop in range(1, hops):
        __cs.move_to(path, hop, false)
    if hops > 0:
        __cs.move_to(path, hops, true)
    if doors:
        __cs.set_channel_scalar("doors", 1)
    pilot.place()
    pilot.execute(__cs)

def ship_out(pilot, path, ability, doors):
    __cs.clear()
    if doors:
        __cs.set_channel_scalar("doors", 0)
    __cs.move_to(path, 0, false)
    __cs.ability("dropship", ability)
    pilot.execute(__cs)

# A ship has gone once the client has reported its squad alive and the count then reads 0 (ours: a ship's squad is a transport squad, which the
# shared wait on squads does not hold, and a count of 0 before the first report is not a departure).
def ship_gone(ship):
    return ship.was_reported_alive() and ship.alive_count() == 0`;

// A squad lowered from a ship has no place() call for the shared wait to mark: mark it, then lower it.
export const DROP_FROM = `def drop_from(pilot, sq):
    carry_mark(sq)
    pilot.drop_squad(sq)`;

export const flyIn = (pilot, path, ability, hops = 0, doors = false) => `ship_in(${pilot}, ${path}, "${ability}", ${hops}, ${doors})`;
export const flyOut = (pilot, path, ability, doors = false) => `ship_out(${pilot}, ${path}, "${ability}", ${doors})`;
export const awaitGone = (ship) => `sleep_until_timeout(ship_gone(${ship}), ${SHIP_CAP})  # open value (ours): a safety net, see SHIP_CAP`;

// A table of timed steps: [seconds to wait first, [script lines]] per step.
export const timeline = (steps, ind = "    ") =>
  steps.map(([wait, lines]) => `${wait ? `${ind}sleep(${wait})\n` : ""}${lines.map((l) => `${ind}${l}`).join("\n")}`).join("\n");
