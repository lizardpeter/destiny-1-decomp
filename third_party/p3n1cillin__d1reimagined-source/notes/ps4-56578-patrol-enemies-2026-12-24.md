# PS4 56578: enemies on patrol (24 December 2026)

#1485 gave each public area a script that places its enemies (`D1_AH_PUBLIC_AMBIENT`), checked offline only. This is what a
tester saw once it ran in the game, what stood in the way, and what is still open.

## What was seen

One player, This PC on Linux, build 56578, emulator fork revision `69424f55`, patrols started from the
Director. Numbers are from the activity host's log.

- Enemies appeared in 19 of the 22 areas that have a list and a script: 4 of 6 on the Cosmodrome and all 3 on the Moon, 6 on
  Venus and 6 on Mars. In most of them every group came, 12 to 25 seconds after the area's script was started.
- They moved and fought. 114 kills in one session were paid as XP and offered for an engram. With every kill dropping one
  (`D1_ENEMY_DROPS=all`) the engrams lay where the enemies fell.
- Groups that had been dead for two minutes came back.
- The Tower was as before. In Restoration, which starts in a Cosmodrome patrol area, that area's enemies stood there too.

Not seen: the Dreadnaught (its patrol could not be started), Cosmodrome areas 0 and 160 (behind closed doors), two players in one
area, and any of it on our servers.

## What stood in the way

| What | Seen as | Now |
| --- | --- | --- |
| A placed squad's objective needs a value before the squad gets a member (F46). The ambient run set it on its own rows only, and its frames are dropped | found by reading, before the first run | the value goes to the instance with the squad (`objective_due`) |
| The own list of a patrol, or of a mission, that starts in a public area names that area's rows too, at their defaults, and was repeated every 10 s | all enemies of the area vanished at once and came back, 6 times in 4 minutes; each time back 0.3 s after the area's own list went out | not repeated once the client, inside the world, has been sent it twice and answered, with `D1_AH_PUBLIC_AMBIENT` on (`own_list_held`) |
| Kills on patrol were counted for no one, as no mission runs there | no XP and no drop | counted as on a step-driven mission (`D1_AH_STEP_KILLS`) |
| Both order tables leave out two ambient bundles: `0x8CC31436` (Venus 120), whose rows differ between worlds, and `0x8A6309EE` (Mars 128) | in the Ishtar Commons (Venus 120) all 7 groups stood still | in a public area's world such a squad takes its objective's first task. Ours, a stand-in: 178 of the 289 recorded orders of ambient squads are the first task, and the nearest one (`nearest-orders.tsv`) agrees with 132 of 214. Seen to move on This PC |
| With `D1_AH_SCRIPTS_LIST_RETRY` set, the start of the scripts waits for a report of the start slice set, which an ambient run never gets, for 6 times `D1_AH_SCRIPTS_START_DELAY` | found by reading | an ambient run waits one delay |

## This PC on Linux

`D1_PATROL_ENEMIES=1` in `linux.env` turns it on for an Orbit session. It uses `lab/script-runner`, as BullShcript cannot be
built from a public source, and a content export made once from the player's own packages
(`lab/script-runner/tools/worldexport.py`, 366 squads in five worlds). The missions are not scripted by it.

Two things the export needed: tags of the Dreadnaught start with `0x81`, not `0x80`; and `0x811C9DC5`, the hash of the empty
name, is not one of them. `d1-oracle serve` keeps the packages open between entries, as an export asks for some 12,000.

## On our servers

The host's changes and the first-task rule (`tools/script-host/src/default_task.mjs`) are the same code there, but the scripts run
on BullShcript with its own export, which has the real number of enemies of each group; the runner on This PC asks for about three.
`D1_AH_PUBLIC_AMBIENT=1` in the full-game profile turns it on. Nothing of this has run there.

## Open

- Coming back into Cosmodrome area 88 from an indoor area, all its enemies were reset once, 10 s later. The one other return in
  the same session was fine. The cause is not known.
- A few groups with no recorded order, most of them brought by a dropship in the original, stand where they are placed.
- Dropships, public events, patrol beacons and the enemies of the Plaguelands are not written.
