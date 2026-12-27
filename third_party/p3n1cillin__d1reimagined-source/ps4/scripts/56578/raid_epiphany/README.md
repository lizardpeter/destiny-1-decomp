<!-- SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project -->
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# King's Fall (`raid_epiphany`) mission scripts, build 56578

Project-authored BullShcript scripts for Destiny 1's King's Fall raid (activities 160, 161, 621 and
625, world `raid_epiphany`). They run on the script-host sidecar ([`tools/script-host`](../../../../tools/script-host)).

## Provenance

- **Not Bungie's scripts.** No reference notes for this raid exist in Fukugen Daihon, and no file is
  copied here. They were written for this project from the **row names of the game's own content** (the
  56578 activity-bundle export, local only, never in this repository), the places, tasks and filters
  those rows have, the definitions of the effects they name (what an effect does, how long it lasts and
  what it reports back), and **one run of the original** on another build and console, seen in a private
  recording that is not in this repository either.
- **One run is an example, not a constant.** It shows the order, who comes when, and what follows on
  what. Every second, number of bodies and position taken from it is marked as an open value, and every
  script says at its head what was not seen in that run and is ours.
- The meaning of a round that nobody can read from rows alone (which plate comes next, what running out
  of time does) is the community's description of the D1 raid where the script says so.
- **The first part seen in the game, the rest offline.** The scripts compile, bind to the content's rows and play from the Hall of Souls to
  `activity_complete` with a made-up client and party (below). In the game one
  player with lab bots has played the Hall of Souls as far as its fifth statue (24 December, build 56578);
  the bots' taking of the Relics was reported for them. Nothing after that has run in game yet. An earlier
  draft of this folder did once, on 5 December, with the lab assist doing the encounters (kfh3, run
  20261205-094522Z); it says nothing about these.

## The encounters

Each encounter's bundle hash is `fnv1` of its file name. Slice sets pair as the raid does: Totems and
Warpriest share one, so do the maze and Golgoroth, and the Daughters and Oryx.

| # | Encounter | Phase row | Encounter bundle (slice set) | Ends when |
|---|---|---|---|---|
| 1 | Hall of Souls | `ring_of_blood_phase` | `raid_epiphany_ring_of_blood` (72) | somebody leaves the room of the chest behind the Portal |
| 2 | Hive ships | `platforming_phase` | `raid_epiphany_platforming` (16) | somebody stands above the lift at the canal's end |
| 3 | Annihilator Totems | `control_phase` | `raid_epiphany_control` (64) | the gate's ten runes are lit |
| 4 | Warpriest | `knight_boss_phase` | `raid_epiphany_knight_boss` (64) | he is dead; the way down is his Portal |
| 5 | Golgoroth's maze | `chamber_phase` | none of `raid_epiphany_chamber`'s rows came into being in the run seen | everybody alive stands at its end |
| 6 | Golgoroth | `ogre_boss_phase` | `raid_epiphany_ogre_boss` (32) | he is dead |
| 7 | Transept | `traps_phase` | `raid_epiphany_traps` (144) | everybody is through the door to the lift |
| 8 | Daughters of Oryx | `scepter_phase` | `raid_epiphany_scepter` (120) | both are dead |
| 9 | Oryx | `oryx_boss_phase` | `raid_epiphany_oryx_boss` (120) | he is dead, some seconds after the chest stands |

What each of them does is at the head of its file (`es/raid_epiphany/raid_epiphany/`), with what is from
the rows, what from the run and what is ours. What several have in common is in `es/raid_epiphany/*.esu`:
a statue and its Relics (`_statue_lock`), blights and those who come out of them (`_blight`,
`_taken_fx`, `_hive_spawner`, `_acolyte_spawner`), the plates (`_sigil`, `_ziggurat`), a pillar of the
Warpriest's (`_monolith`, `_monolith_core`), Golgoroth's pools (`_ogre_pool`), the plates and floating
platforms the Daughters and Oryx share (`_platforms`, `_floating_platforms`), what Oryx himself does
(`_oryx`), the tear his fist leaves (`_portal`) and his other world (`_oryx_pocket`), a chest, a
Portal, an objective.

Regions: each phase's `@phase` region is the region hash of the slice set it plays in, from the export,
as a hash literal; BullShcript takes `0x…` for a slice name that never cracked. The start slice is the
Hall of Souls'.

## How many players

`raids.json` lets a fireteam of one to six start the raid. Some encounters need more than one:

| Encounter | At least | Why |
|---|---|---|
| Hall of Souls | 2 | with one Relic in place there are 5 s left for the other |
| Hive ships | 3 | the gate is open only while a pair of plates on one side is held: two hold, one goes through |
| Warpriest | 3 | he wakes only with all three plates held at once |
| Daughters of Oryx, Oryx | 4 | one is torn out of the world while three hold the plates of his way up |

For the other encounters no number has been worked out. None of this has been tried with a real party.

## Waits that end by themselves (ours)

- The Daughters' door shuts nobody out for good: it opens when the whole party is above it, or 20 s after the first of them is.
- The Daughters' chest goes 300 s after it appears if nobody opens it.
- A lost report does not hang the fight: every wait for one of Oryx' or the Shade's events and orders ends by itself (30 s;
  the Shade on the floor 120 s).
- No limit finishes or skips a fight. The Shade counts as beaten only after the client counted him alive since he was last
  placed; a kill at any time after that counts. Not counted within 60 s, he is placed again.
- One named exception: Oryx' last call. A call of which neither report comes within 30 s is made again, and after five in a
  row he falls, because the raid could otherwise never be finished on a client that does not send them.

## What the client does by itself

Much of the raid is the game's own effects, and the scripts only put them on somebody, wait for what the
client reports, and take them off: a Brand's time and whom it goes to next, the Warpriest's Brand and
its kills, what Golgoroth's Gaze needs, the aura that keeps the Darkness off, who is torn out of the
world and what he can take there, what a Corrupted Light does to Oryx. The host's part for that is
described in [`PROTOCOL.md`](../../../../tools/script-host/PROTOCOL.md): reports with a player's key, a
named member's events and second health, filters by player, status and volume.

## Not written, and open

- The rows no script here uses because they stayed empty in the run seen are named at the head of each
  file: the Hall's Captains, the second canal of the ships, the hard raid's Knights at Oryx, the
  Transept's secret platforms and the slam dunk behind that door, the second chest at the end.
- Difficulty (normal, hard, the challenges) is not read. The run was a normal one.
- Which of the bundles named by no candidate (`block`, `deck`, `hold`, `tower` and others) belong to the
  way into the raid is not known; they are not scripted.
- What the end of an `enrage_timer` does was not seen. The Warpriest's and Golgoroth's cost the
  attempt here, which is ours; Oryx' does nothing.
- **Row shadowing.** A script looks for a member in its own bundle first and then in the others, and a
  scalar row there is taken before the elements of an array of that name: `o_lure[]` (Transept) by
  Oryx' `o_lure`, `sq_visage[]` by the Warpriest's `sq_visage`. The scripts that need the array bind it
  by its own rows.
- The first statue has two Relics, the others have four: two of its four clocks stay unbound, which the
  host says once (`unresolved`).

## Loading it

`scripts.mjs` takes a folder with `es/<destination>/...` under it; this folder is such a folder. The
binder for the world's own group is not in it: the script host writes it in memory from the content's
rows. The rows and reports above need the settings of an activity in `D1_AH_SCRIPTS_ROWS_ACTIVITIES`
(`ps4/profiles/full-game.env`).

```sh
D1_SCRIPTS_DIR_FOR='raid_epiphany=<repo>/ps4/scripts/56578/raid_epiphany' \
D1_BUNDLES_DIR=<content export folder> \
  <the activity host, as for any other activity>
```

## Tests

`node --test test/raid_epiphany.test.mjs` in `tools/script-host`: licence headers; the folder compiles
with no errors and starts `raid_epiphany` with nine phases in order; and, with `D1_BUNDLES_DIR` set (it
skips and says so otherwise), a made-up client and a party of six (`raid_client.mjs`,
`raid_epiphany_parties.mjs`) play the whole raid to `activity_complete`, and what goes wrong for a
party: a song without an aura, a plate left too early, somebody who falls on his way up, a chest not
hurt enough, a round with no light, a player who never comes to the Daughters' door, their chest left shut, reports
of Oryx' or the Shade's that never come. Offline: no emulator, no client, no player.

## A party already past the spot (ours)

Ours: phases 1, 2, 5, 7 ended on a spot on the way out. That wait now also ends when the client reports a later area past the spot (the host says which area bundles are active), so a party that ran or fell past the spot is not held. No timer, and no earlier fight or console wait is touched. Only waits in the phase scripts are covered, not those inside the encounter files. Offline results only: nothing here says how it plays in game.
