<!-- SPDX-License-Identifier: GPL-2.0-or-later -->
# How a strike works (for the next first pass)

Hand-written, kept up to date as we learn; `strike_atlas.py` does not touch this page. Build 56578, d1reimagined
0.1.22, emulator p3n1cillin/d1 576a1ce unless a line says otherwise. Every point carries where it comes from:

- **game run**: seen in a native run of build 56578.
- **executable**: read from the 56578 executable (`d1-eboot descriptors`, disassembly).
- **project**: the project's code or scripts say so (file named).
- **text**: the game's own objective or dialogue text.
- **ours**: our reading, not yet confirmed. Change it when a run says otherwise.

## The pieces

A strike is one world (`cosmo_portal_1` = The Devils' Lair) with several **activity bundles**: the root
(phases, objectives, triggers, the dialogue sequences), one bundle per **encounter area** (squads, objects,
AI objectives), an **audio** bundle (`<world>_audio`: the voice lines `s01_*`, alarm, music, dialogue
triggers) and the world's global group. Each bundle is a list of rows; a row is a type id and an index:
1 squad, 3 AI objective, 4 object, 5 sequence, 29 player trigger, 32 player objective, 33 object filter,
58 trigger volume (project: PROTOCOL.md, row_encoders.rs).

The **script** (ours: `lab/script-runner`, d1script) declares those rows by name and changes their state; the
activity host encodes each change into the row's image and the client acts on it. The client reports back:
squads alive, triggers entered, interactions, which bundles it has loaded.

## What makes each thing work

| Thing | What the client needs | Evidence |
|---|---|---|
| Enemies spawn | the squad row placed with its **cells** (the roster's cell count, from content) and a body count per cell | game run; project row_encoders.rs F46; cells: tools/squadcells.py (bodies per cell are not in squad content: stand-in) |
| Enemies leave their room and fight | the squad's **AI objective** AND a **task index** AND that task's **influencer** | game run; project tools/script-host/src/default_task.mjs |
| A trigger fires | the player in its volume while armed. A player already inside when it is armed counts | game run (pt_wake_playfight01) |
| A squad in an area that unloads | its bundle leaves the client's active list; count it gone or the script waits forever | game run |
| **Use something** (Ghost deploy, console, door) | four rows: the **object**, an **object filter** "players with activity flag F", the **interactable** command on the object enabled for that filter, and **flag F activated** on the players. The client reports **incident 3569** with the object's identifier hash when a player uses it | game run (a Ghost deploy reached the script); project act_cosmo_m1_dome_a_interact.esu, row_encoders.rs `objectFilter` + object `interactable`, script_bridge.rs `ActivityFlag` and incident 3569 |
| The use, as a person does it | stand at the spot, face it, **hold Square ~3.5 s**; the game reports the use ~5 s after the release (the Ghost's animation) | game run (held about 3.5 s, reported about 5 s later). tools/interactions.py lists every use in every recorded run |
| **Remove an object** (a laser web, a barrier) | a **new incarnation** with present 0. Present 0 alone, same incarnation: the client kept the object | game run (webs stayed up with the old form); ours for the new incarnation (not confirmed here) |
| Move a device (door, keypad, light) | the object's device command, channel 2 = position. A **laser beam turns ON at position 1** (tripwires), so moving a web to 1 is not "off" | game run (#369) |
| A console being used over time | device position 0.4 when used, 1 when done | project: The Dark Within's 56578 reference script does this to its keypad (README of act_cosmo_m1_dome_a). Not seen in a strike |
| Voice lines | the audio bundle's **dialogue triggers** (rows `dt_play_<line>t`, type 59, with `._player_trigger`, `._trigger_volume[0]`, `._dialog_sequence`): arm the trigger, and when a player enters, start that instance's own `_dialog_sequence`. Plain `s01_*` / root `m02_*` sequences: the Ghost icon showed but no voice was heard | game run (icon, no voice); project A Guardian Rises: host-stepped dialogue sequences played with an audible rise (checkpoint-2026-10-08). Class: dl_dialog_trigger.esu. Not yet heard |
| Objective on screen | player objective row: mode (1/2 banner, 3 title), nav point, **player mask +0x2C0** | project row_encoders.rs; notes/mission-director.md |
| Objective **progress counter** (current of total) | state **+0x30 = current, +0x34 = total** (i32). State +0x0C picks the definition's display entry (20-byte entries; its type byte +0x22 says a counter shows). +0x10 is a **timer** (0x80800AB3, shown when the bool at +0x2C is set). Scripts: `progress_activate(0, N)`, `progress_update(n)`. Needs the host built with crucible-bots `server-patch/progress_patch.py` | executable: 0x40a964 copies the state to component +0x1B0; 0x40b29b..0x40b2b4 turn +0x30/+0x34 into the HUD's current/total floats; the countdown path 0x40b61e..0x40b64b fills the same floats as total-remaining / total. Not yet seen on screen |

## The usual strike shape (Devil's Lair, read against the objective texts)

Phases follow the root's phase rows (`phase00`..`phase07`). An area fight is: a wake trigger -> squads placed
with their AI objective and task -> wait for them to fall. A **gate** fight seals you in (objects created), has
a **use** that starts it (Ghost deploy), runs **waves** with an objective **progress counter**, and opens as
the counter fills. Devil's Lair: a use, then a progress counter over three waves, three web layers (o_laserweb01..03 with their nutblocks and behaviours) -> one
layer down per wave (objective text + row names; ours until a run shows it).

## Evidence to look for first, per strike

1. The strike's own notes: definition, scripts.
2. The objective texts (notes/<strike>.md): they name the mechanics (hack, defend, progress words).
3. Row names in the content export (`<D1_BUNDLES_DIR>/<world>.json`): webs, nutblocks, placements
   (`sp_*` with `._object` + `._object_filter` = something to use), `po_*` = a progress objective.
4. Restored or reference scripts in `ps4/scripts/56578/` that use the same kind of row (an `_interact.esu`,
   a `_kill_nav.esu` with `progress_activate`).
5. Recorded runs (track, inputs, events) -> `tools/interactions.py` (every use), the
   route a person walked, and where people stood.

## Tools

| Tool | Does |
|---|---|
| lab/script-runner (d1script) | the script runner; offline replay with a simulated game: `offline.py` |
| tools/squadcells.py, volumes.py, tagdump.py, tagwalk.py | squad cells, trigger-volume boxes, raw tags from your own packages |
| tools/squadmap.py | per world: every squad's spawn, every task's firing areas (positions), and the task the squad's own content names, with the evidence and a confidence -> WORLD.squadmap.json/.txt |
| tools/pathmap.py | per world: every control path (row type 56) with its points and marker times -> WORLD.paths.json (the runner's command scripts read it: follow_path) |
| tools/seqdurations.py | each sequence row's length -> WORLD.sequences.json (a voice line lasts its own length) |
| tools/bundlexport.py | the per-world content export the runner reads (rows by bundle), without tiger |
| #1152 (activity host) | dropships: member orders, enabled / placement, passenger rows, the client's reports |
| lab/crucible-bots brainsrun.py SECS pveonly follow map=WORLD route=... | bots on your side in a strike (#1153) |
| d1-eboot descriptors --tag 0x... (built from the project source) | a record's 56578 field layout |

All their outputs are game data: keep them outside the repository (D1_BUNDLES_DIR).

## What we do not have, and make ourselves

Some sources are no longer available. When a source is gone we build our own and say so here.

| Gone or unreachable | What it gave | What we use or make instead |
|---|---|---|
| The restored 56578 scripts (Fukugen Daihon: Devil's Lair, Summoning Pits, Nexus, Undying Mind, Shadow Thief and the story set) | the missions' own flow | our scripts from the content rows, the objective texts and players' playthroughs |
| BullShcript (the script VM) | running .es/.esp/.esu | d1script (lab/script-runner), ours |
| Blam Network's tiger (the content exporter) | the per-world exports | we have exports for 25 strike/raid worlds; **story missions have none**: an exporter of our own on tools/tagdump.py is needed before story passes |
| Fixed layouts we needed | | read from the 56578 executable with d1-eboot (objective +0x30/+0x34 counter, the timer at +0x10) |

## Which squad takes which task

Content never says which squad takes which task: Bungie's server script did (set_task, by name). What content does hold
(tools/squadmap.py reads it):
- **Task names**, as FNV-1 hashes. Cracked against the world's own row words they follow the squads: the blast's tasks are
  left01, right02, mid03, door01, shanks01 ... for sq_fallen_left01 ...; the ship has default_fallen01..04 for
  sq_bossbattle_fallen01..04 and default_bossbattle_boss01 / retreat_bossbattle_boss01 / teleport_on (zone01..05) for
  Sepiks; the refinery has default_trash02_fallen01..03.
- **Firing areas with positions** (the bundle's AI-area tag, class 0x80800548: polygons; firing-area sets list their
  areas), named after squads too (fa_fallen_mid05 is the whole of the blast's 'mid_sniper').
- **Spawns** (the squad definition's spawn points and areas).
A squad gets a task when a task (or default_<name>) carries a form of its name, or a task's only firing area does; place
(spawn beside the area) raises the confidence but never decides alone. Spawn-nearest alone is not trusted: names and places must agree, or the map gives no task rather than a wrong one. One known
limit: the Hangar's ultra has its own task "ultra", which the restored script gave it LAST (wave_2, wave_3, ultra).
Squads no evidence settles keep their script's orders, and the report lists them (none = unknown, not a guess).

## Dropships and what they carry

Bungie's dropships are server driven. Nothing of it is in the shipped scripts we have (the restored ones are gone), so this
is read from the 56578 executable (statically; nothing launched) and offline-tested; **not yet seen in game**.

| Piece | What the client does | Evidence |
|---|---|---|
| A squad's **named member** (`sq_x__pilot`, `sq_tank__tank`) | made from its OWN row: placed and enabled, the client creates the unit (no squad body count needed) | executable 0x1bcd60 -> 0x1be140; project ghost-light note JOIN109 (one Ghost made that way) |
| The member's **placement** (A +0x50 a control path, +0x58 a marker) | the new unit is put at that marker of the path, once (copied only while the member has no unit) | executable 0x1bcec3, per-frame 0x1bcf40 -> 0x1bdc50 (path marker position, 0x167540/0x167750) |
| The member's **command script** (A +0xB0: cookie, first order, count; 64-byte orders at +0xC0) | loaded when its cookie is new and the unit exists; the unit's AI runs it order by order | executable 0x1be5c0, 0x1bd990; orders by the factory 0x1684a0: 0 snap_to, 1 sequence, 2 sleep, 3 move_to, 4 instant, 5 control flag, 6 temperament, 7 set_channel, 8 face, 9 ability (layouts: d1-rsat's atom tables) |
| **move_to / snap_to** (a control path and a marker index) | fly to / jump to the path position at that marker's time | executable 0x1696d0 / 0x169a60; markers from content (tools/pathmap.py) |
| The member's **report** (B, 0x808005D9) | +0 incarnation applied, +0xC the order it is at (the order count once the script ended), +0x10 the cookie it took, +0x44 creation failed | executable 0x1bd010 (B mirrors component +0x1AC), 0x168a60 |
| Member **disabled** (A +6 = 0) | its unit is removed: how a dropship leaves | executable 0x1bcd60 -> 0x1bcae0 -> 0x32e340 |
| The member's **drop** (A +0x8C0: how many squads, which, +0x904 the drop's number; the squad's own row says at +0x75 that it is carried) | the client makes the squad's bodies at the unit, by what its content says, and reports the number and whether it is still at it (B +0x30, +0x34) | `tools/script-host/src/carriers.mjs`; runner side `member.drop_squad(squad)`, `member.is_dropping()` |
| **Passenger seat** (row type 37, e.g. the blast's `skiff_passenger`; A 0x80802213: generation, rider) | its definition names the vehicle member and a socket. Naming a member: that member's unit is made only once the vehicle has one, then seated at the socket. Naming no one (new generation): the rider is taken out: **the drop**. Reports (B 0x8080228D) what it holds once done | executable 0x4087b0/0x408830, 0x1be140 (+0xAB8), 0x408b80, 0x408fd0 |

The runner side (natives.py): `member.activate(path, marker)`, `cs = command_script()`, `cs.snap_to / move_to /
follow_path / sleep / set_channel_scalar / face`, `member.execute(cs)`, `member.script_done(cs)`, `member.retire()`,
`seat.load(member) / unload() / holds(member) / is_empty()`, and `squad.members_from_actors()` for a squad whose
members come from their rows (placed for its orders, no bodies of its own). The Devil's Lair blast uses it
(enc_blast_starfish.es sc_walker_drop): skiff made at the entry path's start -> the Walker boards -> entry path (markers
0 / 2.33 / 6.0 s) -> drop -> exit path (0 / 4.0 s) -> retired, each step on the client's report of the one before.
Host side needs #1152 with D1_AH_SCRIPTS_MEMBER_STATES=1, and D1_AH_SENSE_SCHEMAS with 2:0x808005D9 and 0x25:0x8080228D (lab-base.env has both).
Open: what killed the skiffs 0.3-1.2 s after they spawned as unnamed squad bodies (no frame from us in between); the
ship room's dropship (its current paths are single points; the drop squads spawn in the side rooms).

## Rule for every strike port
Give EVERY enemy squad its AI orders at once, for all encounters, before the first test: a squad placed with no AI
objective and task stays in its spawn room, where it cannot be hurt, and the phase that waits on it never ends. In this
runner that is automatic now: tools/squadorders.py reads every AI objective's task list from content (WORLD.orders.json),
and the runner gives any squad its script left without orders the task of its own name (D1S_DEFAULT_ORDERS=1;
natives.Squad.default_orders; logged 'default orders: ...'). When WORLD.squadmap.json is beside the export
(tools/squadmap.py), the runner takes the squad map's high/medium answers instead (see above). Squads no evidence fits
are logged; give those orders in the script by hand only with evidence. Also: a squad whose cells are all named members (sq_tank__tank, a boss, a dropship pilot) is ONE
body per cell (D1S_ROSTER_NAMED=1), and a phase ends on its boss's fall, not on every add. A dropship and
what it carries are made from their member rows instead (see "Dropships" above): those squads get no bodies of their own.
