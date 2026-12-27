<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# Forge

Build your own missions, raids, Crucible maps and game modes in Destiny's real levels, with the game's own enemies,
bosses and things, and play them in Project Tiger on this PC.

> **Early, and not part of a release.** The editor opens and has been used on Windows. Every part is tested against the game's files, the project's
> script host and its match host, but **nothing made with it has been played in the running game yet.** What is still open is listed under
> "Not seen in the game yet".

Not to be confused with `d1-forge` in `ps4/d1-server/crates`, the loadout editor, or with the [mission sandbox](../../docs/SANDBOX.md), which takes the
game's own missions apart and runs them. Forge makes new ones: it puts enemies, props and starts where you want them.

| | Windows | Linux, macOS |
|---|---|---|
| Building, check, test run | yes | should work, nobody has tried it yet |
| Play in the game | built (with the emulator), nobody has tried it yet | not yet: the start uses the project's Windows script |
| Without the emulator (`native/`) | not tried | not tried |

## Start

1. You need [Node.js](https://nodejs.org/) 20 or newer, your own copy of the game (found as the project finds it: `D1_GAME`, else `paths.json`), and the
   project's script engine `Blam-Network_tiger` (`D1_TIGER_DIR`; a release fetches it, for a checkout see [SANDBOX.md](../../docs/SANDBOX.md)).
   Forge works with the repository it lies in. To build and play with an installed release, set `FORGE_APP` to its folder.
2. Start **forge.bat** (Linux, macOS: `./forge.sh`). The editor opens in your browser (http://127.0.0.1:4747). Leave the black window open while
   you build; closing it stops Forge.
3. The first start reads the whole game once, for about a minute. After that a level opens in a few seconds the first time
   and at once later on.
4. Open one of the samples, look around, press **Test run**, or make a copy and change it.

| Sample | What it shows |
|---|---|
| Salvage Rights | A short mission in the Ishtar Sink with every kind of step in it once |
| The Well Reopens | A small raid in the Templar's Well: three encounters, three checkpoints, Zydron at the end |
| The Long Yard | Rusted Lands made small: own spawns, new cover, a sword in the middle |
| Hold the Throne | King of the hill in the Vault of Glass, with waves, points, rules and a script |
| One Is Crota | One player is Crota, the lobby has to stop him |

## What you can build

| Kind | Players | Made of |
|---|---|---|
| Mission | up to three together | steps (go somewhere, defeat, hold out, boss, use something, wait), talk, rules |
| Raid | up to six together | the same, with a checkpoint for every encounter |
| Crucible map | against each other | where teams begin and come back, cover, relics, vehicles, ammo, zones, points, rounds |
| Game mode, together | against the game | points to win, a clock, lives, rules, a script |
| Game mode, against each other | against each other | a Crucible map with two sides that have a name, a size and a job of their own |

**On the left** is what you can place: enemies of this area or of the whole game (the raid and strike bosses too), props from
any place, trigger zones, spots to use, relics and vehicles, starts and checkpoints.
**In the middle** is the level. Left mouse picks and drags, right mouse looks around, W A S D flies, the wheel goes to what is
under the mouse, F goes to what is picked, T looks down from above. "Cut above" takes the roof off.
**On the right** is everything about what you picked, or the rules of the whole creation when nothing is.
**Below** are the steps of the story, the rules ("when this happens, do that") and your own script.

**Check** lists what stands in the way. **Test run** plays a mission, raid or co-op mode from start to end in a few seconds
without the game, with the same scripts the game's servers run, and says where it gets stuck.

## Game modes

*Together*: say how many points win, how long it takes, how many lives there are. Squads say what each enemy is worth, rules
give points for standing in a zone, for time, for anything. The **Script** tab goes further, in the language the game's own
missions were written in; a click on a name on its right side puts it in:

```
script heavies():
    while true:
        sleep(45)
        if get_points() > 40:
            tell("Ghost", "Minotaurs. Keep the light lit.")
            bring_minotaurs()
            sleep_until(dead_minotaurs())
```

*Against each other*: pick what the match is played as (Clash, Rumble, Skirmish, Control, or Elimination with its rounds), its
time and points, and give each side a name, a size and the words it reads at the start. A Private Match takes twelve players,
six a side (Rumble takes six), so one against six works too. In Elimination a round ends when everyone on a side has fallen;
when its time runs out, the side with more players standing gets it. Rules and scripts do not run in a match: the project's
match host runs those from settings alone.

*One Is Crota*: Crota is a Guardian with Crota's sword. His body, his size and his health are not something a player can
have as far as the game's files show, so the mode makes him strong by what lies in front of him and by who is alone.

## Other names for what the game has

With nothing picked, the right side ends in **Names of the game**. *Change a name* looks through the game's own English texts: weapons, enemies, bosses,
places, modes, whatever the game writes. Pick one and say what it is called in this creation. A name that stands in several places changes in all of them.

- It is the name only. The gun, the enemy or the place stays what it is.
- Only a start from Forge has the new names. The game's files stay as they are, and a normal start shows the old names.
- Plain Latin letters, up to 120. Texts with a number or a button in the middle, and the game's first loading screens, are left alone.

## Play

**Play** builds the creation and starts Project Tiger with it, on this PC's own servers. Your game's files, your saves and the
project stay as they are: the changed pieces lie in a folder of their own and only this start looks into it.

- **Missions, raids, co-op modes:** choose a loaner Guardian (level 40) or a copy of your own. Press through the title screen;
  the creation begins by itself. What is said, clocks, points and "hold to use" stand in a small overlay over the game.
- **Crucible maps and modes against each other:** "Walk around alone" loads the map by itself once you are in orbit, from
  where the side you pick begins. "Play a match" goes through the game's own lobby: Director, Crucible, Private Match, then
  the map and mode the window names. It starts with whoever is in the lobby, and Forge starts one game, yours.
- **Skip this step** in the editor lets a story go on where something does not answer.
- **Close the game** ends it the project's own way, with everything saved.

The project's shared servers do not know your creations, so nobody can join over the internet yet. A second game on this PC
or bots for a match are not wired in yet either.

## Share

*More, Save as a file to share* writes one small `.forge.json`: places, names and rules, nothing of the game itself. Whoever has
Forge, Project Tiger and their own copy of the game opens it with **Open a file someone shared**.

## Not seen in the game yet

- Everything, strictly speaking: the first start in the running game is still to come. The likeliest surprises:
  enemies and relics from other places (they load their models and sounds along), vehicles on maps that never had any, and
  how much the sword does to other players.
- New names for the game's own things. They were read back out of the changed files; the game has not shown one yet.
- Raid bosses bring their body and attacks, not the rest of their fight. Some have shields that only their own raid takes down.
- Zones of Control and ammo crates work as far as the project has them working.

## What it cannot do

- New weapons, armor, models or perks. Forge puts together what the game has.
- One area for each creation. Sending Guardians to another area in the middle of a story is not built yet.
- Trigger zones and spots to use notice the player of this PC, not the others in the fireteam.
- Objectives on the game's own screen take plain Latin letters; anything else is shown by the overlay.
- How strong enemies are comes from the version of the place the game has (Easy, Normal, Hard), not from a number.

## Where things are

| Where | What |
|---|---|
| `forge/creations` in the project's data folder (`%LOCALAPPDATA%\ProjectTiger`) | what you build, one file each; a `creations` folder beside `forge.bat` is used when there is one |
| `samples\` | the five samples |
| `mod.json` | `app`: the folder of the release to work with, instead of `FORGE_APP` |
| `%LOCALAPPDATA%\ProjectTiger\forge` | everything made from your game: read levels (`cache`), built creations (`play`), logs of the last starts (`sessions`, `runs`). Safe to delete while Forge is closed (not `creations`); it is made again |

## When something is wrong

- The window of the test run or the game says what stopped it, and where the servers' logs of that start are.
- "A Destiny session is running": close the game, also one another mod started. Forge never closes one that is not its own.
- A level looks odd after an update of Forge: delete the `cache` folder above.

For whoever changes it: `server.mjs` is the start. `lib\surface.mjs` and `geometry.mjs` read levels, `story.mjs` writes the
scripts, `content.mjs` and `crucible.mjs` put things into the packages, `build.mjs` puts it all together, `relay.mjs` stands
between the project's activity host and its script host, `session.mjs` starts and watches the game. The page is in `web\`.
Everything reads the project from its folder at run time and writes nothing there.

Licence: GPL-2.0-or-later. `web/vendor/TransformControls.js` is from three.js (MIT); three.js itself is the copy of the mission sandbox.

The samples hold names, positions Forge's makers chose, and rules. No file here is from the game.
