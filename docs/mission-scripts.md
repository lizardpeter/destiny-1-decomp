# Mission scripts

Destiny's activities, encounters and much of its sandbox setup are scripts compiled to Havok Script bytecode
(a Lua 5.1 derivative; chunk format 14). The X360 internal alpha (3 Dec 2013, build 36735) keeps them whole,
with debug information, in seven of its packages. Everything below is alpha data: the alpha is used for
structure, and nothing here is presented as retail 01.33 until the retail scripts are read and compared.

## Tools and output

- `tools/scripts/hks.py` reads a format 14 chunk and disassembles it; its docstring gives the layout.
- `tools/scripts/alpha_scripts.py` fetches the script packages `target.toml` lists (source `x360-alpha`, sha256
  pinned) and writes `analysis/x360-alpha/scripts/`: one listing per script tag, `<package>/<name>.txt`
  (wrapper fields, then every function's constants, locals, upvalues and instructions with line numbers), and
  `scripts.tsv` (one row per tag: package, entry, tag, name, compiled path, source, chunk size and sha256,
  functions, instructions, constants, bound names, dependencies). The packages decode with the 01.33
  executable's Oodle.
- `tools/scripts/test_scripts.py` (CI: tools.yml) checks the reader on chunks it writes field by field (every
  field, the exact disassembly text, damaged chunks refused) and, with the executable, extracts the packages
  again and requires every committed file to be identical. Six deliberate faults in `hks.py` (padding counted
  from the buffer, B and C swapped, the constant bit, the trailer check, the jump target, the opcode range) each
  fail it.

## The format

A chunk starts with the Lua 5.1 header (`\x1bLua`, 0x51, format 14), eight bytes that say big-endian, 4-byte
int, size_t, instruction and number, float numbers, then 7 and 0, and a table of 13 type names (TNIL to
TSTRUCT). The main function follows, then a fixed trailer (u32 1, u32 0) in all 152 chunks.

A function holds its counts (upvalues, parameters, vararg flags, max stack), its instructions (aligned to 4
bytes from the chunk's start; the padding bytes are 0x5f), typed constants, a u32 debug flag with the debug
information when it is 1 (line per instruction, locals with their pc ranges, upvalue names, source and line
range), and its child functions. Every alpha chunk has the debug information.

An instruction is A (8 bits at 0), C (9 bits at 8), B (8 bits at 17) and the opcode (7 bits at 25). These are
Havok Script's field sizes, and the opcode numbers are those of the open-source hksc compiler
(github.com/Jake-NotTheMuss/hksc, `src/lopcodes.def`) without the bit-operation opcodes it compiles in only for
Black Ops III. Evidence that this is the table the alpha used: its code uses 45 distinct opcodes, all at or
below GETGLOBAL_MEM (91); every one of the 41,781 DATA words follows GETFIELD, GETFIELD_R1, GETTABLE_S,
GETGLOBAL_MEM, CLOSURE or another DATA, never an arithmetic, call or jump; and decoded code reads as its
constants say (the main
function of `c_encounter__story_common` builds `_M`, sets `decl_name`, fetches `print` and `assert` and defines
`import`). Nil constants are cache slots: each GETGLOBAL_MEM is followed by a DATA naming one.

The tag around a chunk (class `80800b48`) carries the script's dotted name, its compiled path, the names it binds
(the functions the engine calls: `init_d_execute_impl`, `main_d_execute_impl`, `import`, ...), two tag
references into the activity's main host-only package and the compiled paths and tags of the scripts it
depends on; `alpha_scripts.py` documents the offsets.

## Census

165 script tags, 152 with a chunk (13 tags name a script without code), 127 distinct chunks; 1,817 functions,
124,325 instruction words.

| package | source kind | tags | functions | instructions | bound names |
|---|---|---|---|---|---|
| 360_globals | `.bs` | 25 | 356 | 72,015 | 306 |
| 360_hostonly_venus | `.es` | 27 | 252 | 10,304 | 123 |
| 360_hostonly_venus | `.esp` | 8 | 183 | 6,651 | 83 |
| 360_hostonly_venus | `.esu` | 46 | 543 | 17,084 | 347 |
| 360_hostonly_venus | `.bs` | 2 | 20 | 306 | 16 |
| 360_city_tower | `.es` / `.bs` | 5 / 2 | 109 / 20 | 4,570 / 306 | 81 / 16 |
| 360_hostonly_action_mock | `.es` / `.esu` / `.bs` | 1 / 10 / 2 | 8 / 139 / 20 | 904 / 3,622 / 306 | 4 / 94 / 16 |
| 360_hostonly_pvp_factory, _greenhouse, _marsbattle | `.bs` | 7 each | 51 each | 2,631 each | 37 each |
| (same) | `.es` | 1 each | 4 / 4 / 6 | 92 / 92 / 180 | 2 / 2 / 2 |

Against the lost v46 research (analysis/research, recovery addendum §327): its census of
`360_hostonly_venus_0cdc_0.pkg` (same sha256) reported 27 `.es` trees with 252 prototypes and 10,304
instruction words, which this reader, written without it, reproduces exactly; the test checks it. For `.esp`,
`.esu` and `.bs` it reported fewer (7, 30, 1 trees) because 18 entries and one block were unreadable to it;
all 84 entries read here. Its "root bindings" (150 for `.es`) are a different count from the bound names
here (123) and were not defined in what survives.

## What the scripts are

- `360_hostonly_venus`: the Venus chapter 2 story missions (`venus_chapter_2_mission1` to `4`, `.esp`) and their
  activity script, strike 1 (missions 1 to 4), a bounty, an ambient encounter script per zone
  (`enc_<zone>_amb1.es`), mission encounters (`enc_entrance_ch2m1`, `enc_south_tides_ch2m3`, ...), a loot script
  per zone (`loot_<zone>.esu`) and the shared utility scripts: `dropship_encounter`, `wave_encounter`,
  `ambush_encounter`, `simple_encounter`, `kill_squad_objective`, `collect_loot_objective`,
  `countdown_objective`, `destructible_objective`, `interactable_objective`, `trigger_volume_objective`,
  `dialog_trigger`, the public-event scripts (`u_event_*`), `vex_warp_gate`, `venus_raid_pillar_switch`.
- `360_globals`: shared libraries (`util.mathlib`, `weapons.weapon_utils`), the game manager, the player datum
  (`players.player_datum`, 29,906 instructions), sandbox configuration, character stats, damage, and the weapon
  stat translation for each weapon type (auto, pulse and scout rifles, hand cannons, machine guns, rocket
  launchers, shotguns, sniper rifles, submachine guns, laser blasters).
- `360_city_tower`: the Tower's ambient encounters, which place the vendors, NPCs and patrols.
- The PvP maps: free-for-all and slayer.

A mission script runs as coroutines over the engine's objects: it sleeps until predicates such as
`enc_entrance_ch2m1.sq_fallen_captain.alive_count() == 0` or `md_c2_m1_d010.is_done()` hold, starts dialog
and objectives (`objective_begin`, `objective_end`), and drives encounters through the engine's methods
(`place`, `drop_squad`, `add_wave`, `add_squad`, `respawn`, `kill`, `activate_temperament`,
`cs_dropship_open_doors`, `set_objective`, `test_any_inside`). The squads, spawn points and trigger volumes
it names (`sq_fallen_captain`, `pt_entrance_md01`, `tv_entrance_md01`) are data tags in the activity's main
host-only package (`360_hostonly_venus_00dc`), not script; reading those is next.

## Running D1 Reimagined's scripts in the backend (research, `D1B_SCRIPTS=1`, P0033)

D1 Reimagined's `ps4/scripts/56578/<world>/es/<world>/` folders (third_party, GPL) are their own
scripts for build 56578, written from the content's row names and one live capture of each world
(their READMEs say what each part rests on): not Bungie's. `backend/src/script.rs` is our interpreter
for the subset of BullShcript those 68 folders use (every one loads; a test checks it): indentation
blocks, decorators, declarations (`<type> <name> [bind(...)]`, `static_array<type, n> name`, `bool name
= false`), `def`/`script` functions, `if`/`elif`/`else`, `for`, `while`, assignment, `and`/`or`/`not`,
comparisons, arithmetic, calls, attributes, indexing and lists; `sleep`, `sleep_until` and
`sleep_until_timeout` re-evaluate their condition every 100 ms.

- **Binding by name.** Every row of every activity bundle has a name, its script path
  (`analysis/ps4-0133/worlds/rows.tsv`, from `tools/packages/sensor_bundles.py`): in A Guardian Rises
  `cosmo_m0_phase00_highway.obj_m0_phase00_m1._player_objective` is 992BB471/32/3. A declaration in a
  phase binds to `<phase>.<name>`, a class instance's field to `<phase>.<instance>.<field>`, a
  declaration in an encounter file (`@activity_bundle(0x<group>)` or `("<name>")`) to `<name>` in that
  group. The root's `@activity_bundle("<name>")` gives the mission's group (FNV-1 of the name).
- **Order.** The root's `@startup` scripts, then each phase in the root's order: `init`, `main`,
  `complete`.
- **Natives.** Lifetime `set_state` and `end_game`; `all_players_are_ready` (the client's spawn
  incident, 566 or 2014); player objectives (`set_incoming` mode 1, `set_active` mode 3, complete and
  clear the cleared image, D1 Reimagined's reading of 56578's objective rows); cinematics (start, and
  done on the client's 891/1726); player triggers (`is_triggered`, from the client's incidents, below).
  squads, objects and sequences (below). Everything else is
  logged as having no known effect: a command does nothing and a predicate answers *unknown*, and a
  script that needs an unknown value holds there. Nothing succeeds on a guess.
- **A Guardian Rises (one run, 960x540).** startup (pregame); the intro phase waits for the spawn
  (566) and sets the lifetime active; the highway phase announces `obj_m0_phase00_m1` (incoming on
  992BB471/32/3, 15 s for the incoming sequence, which is unknown, then active), places the pigeons
  (no effect yet) and holds on `obj_m0_phase00_m1.reached()`, a player trigger the backend cannot yet
  read. Not seen on screen: the incoming stage fell under the fade-in after the spawn, and a Nav Mode
  check (the touchpad) did not fire on the bench; whether the client shows the objective is open.

**Player triggers.** An incident names a row by a sensor client ref (type `0x808004B1`: u32 group,
the kind plus 1 in 7 bits, the index plus 0x8000 in 16 bits, MSB first). The backend finds them at
any bit offset of message 18 by the groups its rows are named by (as the tiger test harness does; D1
Reimagined reads a 3403's trigger at body bit 303). The 49-bit 3403 bodies seen every second before
were the incident's header alone (a u32 incident number counting up, then the submitter); a trigger
the player is in adds its ref. A trigger the client reports joins the scripts' `triggered` set, and
the host re-sends it with a new arming: at arming 0 the client reports it every second while the
player stands in it, and the live host answered the first report with a new arming (D1 Reimagined's
capture: 0x0707; a trigger fires at most once per arming).

Run (A Guardian Rises, `D1B_SCRIPTS=1`, 640x360, about 1 frame a second on the bench), walking the
highway with the bench's `W@<secs>+<x>/<y>` presses (`D1_STATE_PRESS`: face a point with the right
stick, walk to it, one point after another; waypoints from D1 Reimagined's recorded route
`missions/routes/enter_the_wall.json`, given on the command line, not copied): the client reported
ECF574B5/29/31 at the spawn (as D1 Reimagined saw), then 992BB471/29/42, /31, /32 and ECF574B5/29/32
to /34 along the highway, each once after its re-arming. At the Wall the client reported
992BB471/29/30 (`obj_m0_phase00_m1._player_trigger`, `pt_first_obj`); the scripts then completed and
cleared `obj_m0_phase00_m1`, ended the highway phase and began `cosmo_m0_phase01_breach`, announcing
`obj_investigate_wall` (incoming, active), and the client reported the breach's triggers 3C2F5ED5/29/46
and /47. The first phase change driven by the mission's own scripts. (A first walk stuck on a ledge
at (327.7, -820.2); the bench's jump when stuck had to last longer at 1 frame a second.) A second
run repeated it to the Breach's two triggers, then went on into the Wall along D1 Reimagined's
`breach.json`; at (345.9, -796.7) the game stopped logging and was gone two minutes later with no
error of its own (the bench's 7 GB limit; not yet the Breach platform).

**Incident names.** `tools/packages/incidents.py` reads the client's incident registry (class
0x80800659, 3,902 records: index -> FNV-1 name hash) into `analysis/ps4-0133/incidents.tsv`; a name
is kept where exactly one candidate string hashes to it (candidates: the executable's strings, the
mission scripts, D1 Reimagined's catalogue and the tiger test harness's incident names; 213 named).
The backend names incidents from it. 566 is `player_spawned` and 2014 `player_spawned_initial`
(the labels were the other way round before); 734 is `any_kill`.

**Squads** (`backend/src/squads.rs`). The client makes a squad's members itself: every frame `00102c10` takes,
per member cell, the count the host's row asks for (`+0x2C` cells, `+0x30` one i16 each, copied to the component's
`+0x430` by `00104990`), less the cell's dead and its live members, and spawns the rest. The row has to name every
cell: with none the client copies nothing, and the Breach's squads then ask for nobody. (This was why no Fallen
ever appeared: `place` sent no cells, on the reading that the authored counts would stand.)

- **Cells and counts.** A squad's cells are its definition's (class `0x808012d9`; `tools/packages/squads.py` ->
  `analysis/ps4-0133/worlds/squads.tsv`, 11,391 squad rows). A placed squad asks for one body per cell unless its
  script gives its own counts (`set_member_counts`). The live host's hangar agrees: `sq_m0_fallen_init` [1, 1],
  `init_b` [1], `gating` three cells. A cell also holds three loadout lists, one per difficulty; their length is
  **not** a count (D1 Reimagined's exporter reads it as one): `001793c0` makes one body and picks one entry of the
  list by weight. 1,414 squads have a list longer than one.
- **Objective and task.** A squad names its group's AI objective (kind 3) and a task of it by index and influencer.
  `objectives.tsv` has every objective's tasks; a task's influencer is the place of its name in the objective's
  name list, and the live host's three pairs for the hangar, (2, 1), (6, 7) and (7, 5), are in it. The names are
  FNV-1 hashes; of the 38 in this mission's three objectives 29 were found by trying words. A group with one
  objective gives it to all its squads; `set_objective` and `set_task(name)` override. Our overlay scripts
  `breach_squads.es`, `graveyard_squads.es` and `hangar_squads.es` give this mission's squads their tasks (by name:
  `sq_fallen_garage_exit` and `garage_exit`) and the two hangar squads the live host's counts, [3] and [1, 2].
- **Not placed.** Squads of the groups the mission's scripts run go out as the live host sent them, with their cells
  at 0 bodies, until a script places them. Squads of other groups stay at the client's default.
- **Placed early.** A value set for a row of a slice set the client has not started loading waits for the row
  (`RowTable::set_value`); it used to be lost.
- **Alive and dead.** The sense's B value (`0x80800357`) has the generation at `+0x00`, the dead per cell at `+0x1C`
  and at `+0x0C` a count of members that is **not** the living ("Squads that seem to vanish", below).
  `alive_count` is the bodies wanted less the dead, once the client runs the squad's own generation.
- `respawn` advances the generation. Temperaments (`+0x10`) and named members placed by their own rows (kind 2) are
  not sent: a named cell's body is made as an anonymous one.

Runs (A Guardian Rises, 640x360, the imported Warlock, `D1B_START_SLICE`, about 1 to 4 frames a second):

- **The Breach (24).** All 16 squads the scripts place filled to their counts, 24 Fallen from the corridor to the
  garage. The Vandal and Dreg of `bouncedown_c` and `wall_l_c` walked from (463, -791) and (487, -791) into the
  corridor at `drop_downs_c` and shot at the player there: "Guardian Down, Vandal, House of Devils, Shock Rifle",
  and a respawn. Fought back (a test program holding the controller, `D1_PAD_FILE`), the Vandal died: the client
  reported `kill`, then squad 24 with 0 alive and 1 dead, the backend paid the kill's 50 combat experience, and the
  Vandal did not come back.
- **The graveyard (96)**, not reached before: the player spawns at (357.8, -655.3) at the edge of the Divide and
  five of the six squads the scripts place reported their full number, 8 Fallen, by the end of the run; the sixth,
  `drop_2`, had its member in the client's list and had not reported it.
- **The hangar (104)**, not reached before: the player spawns at (123.9, -573.9), a closed-off room, and the four
  squads of its first objective fill (3, 1, 1, 1: the last three on and around the ship). They hunt: one of the ship's
  came through the south door into the player's room and killed the idle Guardian; killed in turn, it was counted
  dead and did not come back. The room's west side is a closed shutter; the way on is the south door, about
  (118.6, -576.2), then west. The run did not get further (the test program's walk stuck at (110.1, -583.3)), so the
  second objective, the last two squads and the mission's end are still not seen.
- **Squads that vanish** (`sq_m0_fallen_gating`, the Breach's `f` squads): they do not; see below.

### Squads that seem to vanish

Nothing removes them. The number at `+0x0C` of a squad's sense, which was read as "alive", counts the members that have
arrived in the squad's present firing area. When the squad's objective gives it another area it falls to 0 at once and
goes back up as the members get there. That much is the original game's behaviour, and our reading of the sense was
wrong. But our host also made squads change area more easily than they should ("Our part in it").

**The binary** (01.33):

- The squad's B value is its component from `+0x1AC` (`00105230`), so `+0x0C` is component `+0x1B8`, set there from
  `00105330`: the members for which `00138190` holds. That test compares the member's record `+0x14C` (table
  `025d7a28`) with the squad's `+0x274`; it does not look at life. The living are counted by `00103f70`, which
  only the spawner and its neighbours call. It is never sent.
- Squad `+0x274` is a firing area set, a kind-42 row (`__influencer_firing_area_set_N`). An objective's task holds one or
  more of them (0x24-byte entries: the most bodies at `+0x08`, the least at `+0x10`, a margin at `+0x14`, the row at
  `+0x1C`). `00173820` shares a task's squads out over its sets each frame, best-ranked set first; `00105c50` stores
  the set chosen in the squad (`+0x274`, its number at `+0x3F0`). A squad that has a set moves to a better one only
  when it is better by more than the margin, 4 in all the sets of these tasks. `00104990` sets `+0x274` to none for a squad
  without an objective, or to the row named at A `+0x08`.
- Member `+0x14C` is the last of those sets it was in: `00136ad0` writes the squad's set there when the member's place is
  inside one of the set's areas, and `0014d480` clears it first on AI event 0x27.
- A squad without a task has no set, and none equals none: all its members count, always.
- A member that dies or is deleted while the squad holds it is counted dead (`00137a80`/`001380c0` -> `0017abb0` ->
  `001053f0`). One that was only gone would be asked for again the next frame (`00102b60` -> `00102c10`), not after
  20 to 60 s.

**The packages.** Only squads whose task has several firing area sets were seen to do it:

| Squad | Task | Sets | Seen |
|---|---|---|---|
| hangar 7 `gating` | `gating` | 3 (rows 46, 19, 20) | 3 -> 0 -> 3, four times |
| hangar 8, 9, 10 `on_playership` | none | - | steady until killed |
| Breach 44, 47, 49 (`dropdown_f`, `floor_f`, `wall_r_f`) | `drop_downs_f` | 3 (221, 222, 223) | all three together |
| graveyard 14 `drop_1` | `drop_1` | 3 | 1, 0, then 1 and 2 |
| graveyard 17 `upgrade` | none | - | counted at once |

`gating` is the hangar's only task with more than one set, and the three Breach squads are exactly those of one task.

**The log** of the hangar run. At the start 7 counts 1 at 07:56:19.99 (made, no set yet: none equals none), 0 at 07:56:21
(set given) and 1, 2, 3 from 07:56:35 to :40 (they arrive). The first fall in play, 08:02:09, which the list of three
left out, is one second after the player's respawn at 08:02:08; all three were back at 08:02:29. The later ones come
back one at a time, the first after 33 to 52 s and the last after 58 to 70 s. The graveyard's `drop_2`, whose member
was in the client's list and had not been reported, had not arrived at its task's one set.

D1 Reimagined traced the same test and the same set at `+0x274` (`notes/ps4-sensor-sense.md`,
`ps4-56578-hangar-squads-2026-10-29.md`), then took `+0x0C` for the living from two deaths. A death lowers it too: the
dead leave the squad's list.

**Ruled out** as causes: the AI budget `0042f7c0` (no limit below six players, table `015bf380`); a lapse of authority (the
grant has no time limit in `002a1c40`, and `002a1ab0` acts on a block only when its revision changes, which ours never
does); and members removed by our rows (`00104990` drops them only on a new generation, `00103b80`; the only cut to the
wanted number, `00103d90`, is in `00103630`).

**Our part in it.** Every row a frame carries is applied, changed or not (`002d0cd0` marks it, `002d2f30` hands it to the
component without comparing), and `001046b0`, which `00104990` calls each time, sets the squad's `+0x3F0` to -1: it has no
set any more, so the next frame gives it the best one without the margin. The live host sent a row once. Ours repeated
**all** rows every second for as long as a declared slice set's group had not been sensed. In the hangar run
that was from 07:56:05 (slice set 96 declared) to the end: the log has no "its rows are bound" after it. So a squad
between two nearly equal sets changed over at every crossing. `RowTable` now repeats, after the first 20 s, only the
rows the client may not have bound (`unbound`). Whether this caused each of the four falls is inferred, not seen.

**In the backend.** `squads::Sense::in_area` is that number, only logged now. `Life::of` gives a script the wanted less the
dead. Before, a squad with one of three members in its area was `alive_count` 1, and one on its way was unknown. The
scripts here only ask whether anyone is alive, so none went on wrongly.

Not proven: what makes the objective choose again (after the respawn it looks like the player's place), and the
members' positions during a fall. To see it: while the log says `in_area: Some(0)`, `bot.py look` should still list
three members for squad 7, with `sense_matches` false and their places moving. With the rows no longer repeated the
falls should be rarer, not gone.

**Woken scripts.** A `script` function used as a value (`sc_breach.wake()`) starts on its own
thread; all of a mission's threads share its objects. Encounters' own `@startup` scripts are woken
when the mission starts.

**Objects.** `create`, `destroy` and `set_device_position(p)` set an object's A value
(`0x808007D9`): `+0` incarnation (counts creations), `+4` the device revision, `+8` present, a
row reference (none) and a command list. A moved device carries one device command (`0x8080279A`,
three (i32, i32, f32) channels) at rest but for channel 2 = (revision, 0, position): D1 Reimagined's
reading of a live capture (their F41/F52). The codec gained what that needed: typed values (kind
34) and tagged ids (kinds 24/25; the writer 0x1028F90 takes the kind from the id, 0x2CB180, and
none is kind 22) for encoding, and counted structs that are not array types (0x808046B4's list),
which it had decoded as always present.

**Our own script files.** `backend/missions/56578/<world>/` holds scripts of ours, loaded after D1
Reimagined's (a file of the same name replaces theirs). `act_cosmo_m0_highway/breach_lights.es`: the
Breach's light-up, which their scripts leave out (on `pt_nux_ghost_light_up_start`: 22 s, the
control, door and gating-light props created, 2 s, control and gating lights to position 1; the
order is their reading of the 01.24 reference recording, the move their reading of a live capture).

**A walked-into slice set's rows.** The client binds a slice set's rows when it has loaded the set,
which on the bench is minutes after it reports loading it; rows it binds are pending until a full
list names them, and while any is pending nothing in a list is applied (`0x2D1600`). The 20 s of
full lists after the report had passed: with `D1_TRACE_PENDING` the Breach's 150 rows (slice set
24) stayed pending for good and none of its triggers reported (D1 Reimagined's F38/F40 had the same
symptom for another cause). The host now keeps sending full lists until the client senses a row of
each new group that has sensed rows. Run (A Guardian Rises, `D1B_SCRIPTS=1`): pending cleared after
four traces, the client then sensed FC0E45A3, and the Breach's triggers reported: the hall's 103
and 105, the light-up 120-122. On 120 our `breach_lights.es` created the control, door and
gating-light props and moved the control and the gating lights to 1; the scripts went on through
Investigate the Wall and Find a Weapon to Go to the Graveyard, waking `sc_breach`, which placed the
Breach's squads.

**The grey barrier.** Two runs stood at the barrier, (408.6, -788.2): moving only the control and
the gating lights, first with channel 2 alone (D1 Reimagined's F52 reading), then with every
channel (stamp, position, position) as in their F41. The third moved the door lights too, as the
01.24 reference's activation (JOIN210) and their activation step (`agr-b-activate-c.txt`) do: the
barrier opened, the walk reached the rifle, its trigger 992BB471/29/35 reported, and the Breach's
east triggers (108-110, 118) and 3C2F5ED5/29/48 followed. The player has the imported character's
own pulse rifle, so the starter rifle's drop is not needed to go on. Not seen: Fallen (no squad
reported members, no kills); the walk stuck at the corridor's north turn near (466, -807), where
D1 Reimagined's route needed hand alignment too.

**Starting further on.** `D1B_START_SLICE=<slice set>` (research, P0100, with `D1B_SCRIPTS=1`) starts the player in that slice
set, and the scripts go from their first phase, which waits for the player, to the first phase of that region: 24 the
Breach, 96 the graveyard, 104 the hangar. The walk from the highway to the Breach took 45 minutes on the bench.

**Kills.** An envelope whose chain names `kill` (1825; it follows `any_kill`, 734) and not
`player_died` (2079) is the reporting player's kill, as D1 Reimagined read a PvE capture. The host
calls `rewards::activity_event(Kill { combatant: 0 })` for it; the body that names the victim
(selector 1, `0x80800AAB`) is not decoded, so the combatant is 0. Seen in a run (above); the player's own
death comes as `any_kill`, `kill`, `player_died` and pays nothing.

**Incident envelope.** Message 18 both ways is `0x8080097D` in the wire schema: a 5-bit count of
12-bit incident indices, a raw u32 list (`0x808046B4`, 1-bit count), and one body for all of them:
a 9-bit **byte** count, then the bytes. (The 49-bit bodies above were 49 bytes: the earlier reading
took the count for bits. The captured 3403 is 54 bytes, which only the byte count fills.) The
backend decodes it with the schema and can encode one (`encode_envelope`) for incidents of its
own; none is sent yet.

**Sequences.** `start` sends the sequence's A value (`0x808029A1`): `+0` the start (the host's
frame stamp), `+4` a new step (0xFF is never played; a change plays it), the pair list empty and the
target none: D1 Reimagined's encoding, with which their host played the Ghost's dialogue lines
(JOIN190). `is_done` is not known (a sequence has no B part), so the scripts' timeouts end the waits.

Next: the starter rifle's world-loot drop (host incident 1851, body `0x80800CB6`) and
its claim (service 601).

### The Breach's waves

`backend/missions/56578/act_cosmo_m0_highway/bundle_fc0e45a3.es` (ours) stands in for D1 Reimagined's file of
that name, which places the Breach's 16 squads at once. Now each trigger brings its own squads. Unit-tested with
reported triggers and squad counts; **not yet run in the game**.

The boxes and spawn points are read from the packages (bundle `0x80CB8167`: the volumes in `0x80CB8215`, the points
in each squad's definition), x and y in metres, in the order the way passes them:

| trigger | its volume | squads | their spawn points |
|---|---|---|---|
| 108 `pt_fallen_1b_spawn` | 397..428, -823..-811 | first_vandal | (453, -807) |
| 110 `pt_fallen_c_spawn` | 461..472, -823..-797 | bouncedown_c, wall_l_c | (465, -800), (464, -799) |
| 111 `pt_fallen_melee` | 486..501, -802..-781 | dropdown_e | (490, -798) |
| 112 `pt_fallen_arena_spawn` | 505..520, -824..-812 | 1c, 2 | (533, -816), (535, -812), (527, -819), (524, -828) |
| 114 `pt_corr_spawn_b` | 512..526, -728..-715 | dropdown_f | (487, -721), (486, -728) |
| 115 `pt_corr_spawn_b_melee` | 505..519, -728..-715 | floor_f, wall_r_f | (508, -722), (496, -720) |
| 116 `pt_corr_spawn_b_rear` | 482..497, -733..-718 | dropdown_g, wall_l_g, h | (476, -721), (474, -729), (466, -715), (465, -712) |
| 106 `pt_fallen_vandal_spawn` | 425..446, -734..-683 | garage_vandals_2 and _3, garage_melee | (412, -717), (427, -704), three at (394, -707) |
| 107 `pt_fallen_3_spawn` | 419..430, -732..-685 | garage_exit | three at (402, -681) |

- **Evidence.** Which trigger brings which squads is from D1 Reimagined's notes (ps4-56578-breach-sequences-2026-10-31),
  which read it from Blam Network's reconstruction of the encounter; that was not read here. Their independent capture of a
  live host shows the same 16 squads change in the same order, and the volumes and spawn points above fit. The other 14
  squads never changed in that capture, so they are not placed.
- **A missed trigger** costs its own wave only: every wave is a script that waits for its trigger alone. The garage also
  starts on 107 or `pt_exit` (119). The waves start with the mission, because the phase that used to place the squads
  begins up to a minute late (its objectives' 15 s timeouts) while the player walks on.
- **The garage door** opens with the last wave: when one of the five is left, or the player is at 119. The way is shut
  until then, so there are limits, both ours: 300 s for the fight, 30 s for 107. That the door opens at that moment is
  inferred (the last wave's spawn points are behind it; the reference video has it open after the fight).
- **Which object is the door** is not settled, so two are moved to position 1, as in D1 Reimagined's first run through.
  Their later runs opened it with prop 3 alone, but in the packages prop 3 (`o_breach_cables`) is a hanging cable at
  (535, -816, 28), 180 m away. Prop 2 (`o_breach_doors_exit`) has the model of `o_breach_doors_lights`, which opens the
  grey barrier here, and the same turn: the barrier's offset from the one puts the other's door at (415, -685, 8),
  on the way out of the garage.

What the Breach still lacks, and what each needs:

- **The Fallen's entrances** (vaults, drops, the grate climb): a member's own row (kind 2, `0x80800868`) with a command
  script at `+0xB0`, and its squad's count 0 for that cell. Needs a native such as `actor.enter(<action>)`. The actions
  are in D1 Reimagined's `d1-breach-waves.py`.
- **The tripmines' beams** (`o_fallen_tripwire_1` to `_7`): the live host created them with the device channels (0, 0, 1.0),
  (0, 0, 0), (0, 0, 0) and on 104 `pt_tripmines` sent channel 2 as (1, 0, 1.0), one every 0.2 s (their F52). Our
  `set_device_position` sends all three channels alike. Channel 2 alone did leave the barrier closed here, but in a run
  that did not move the door lights either, so that run does not count against it.
- **The starter rifle.** The host has to send incident 1851 (`gather_material`, body `0x80800CB6`: the nonce at `+0`, the
  recipient at `+0x40`, which is the activity host's own id by their measurement, the position at `+0x60`, the world at
  `+0x70`). The client queues it (`00532e00`, `00589f70`, `00589e80`) and makes the rifle (`005896a0`) only when the nonce
  is that of one of the character's pending loot records (profile `+0x3E98`, 0x38 bytes each) and the world is its own (3 in
  the Breach, by their measurement). Walking onto it calls service 601. Missing here: the pending record in the profile, the
  answer to 601 (`0x808017AB`), and the grant with the record's removal. The incident alone does nothing.
- **The loot chest** (`o_chest_primary_weapon`, prop 7, at (535, -737)). In the live capture the client reports 1851 with
  1131 (`tutorial_weapon_special`) when it is opened and the server gives the class's special weapon (their F49).
  Missing: a host handler for 1131, paid once a run, and which value creates the chest. It is not created here: it
  would open and give nothing.

### Audit: every mission's scripts without the game (`backend/src/audit.rs`)

All 68 script folders (68, not 69) run in a test, in 3 s, against a simulated client: the player is ready after a
second, enters every trigger and volume a script asks about, uses every object that is there, enabled and able to
report it, sees each placed squad and kills it, and watches each cinematic. The simulation tells the scripts only what
the host can learn from the client; what the host cannot know stays unknown. Time is simulated by a `Stage` under the
interpreter; the backend runs the same code on real time.

- `cargo test --release` runs `every_mission_runs_to_its_end_but_the_known_ones`: 63 missions must end, and the five below
  must be the only ones that do not.
- `cargo test --release audit_of -- --ignored --nocapture` prints the tables. Each mission also runs a second time with
  unknown waits taken as met after 10 s, only to list what it would need later.
  `D1B_AUDIT_WORLD=<world> ... trace_of` prints one mission's run; `D1B_AUDIT_ROWS=<file>` writes the rows it asks about.

**This is a test of the scripts and the interpreter, not of the game.** It says that nothing in the host stops a mission.
It does not say that the player can walk the route, that a squad has room to spawn, or that a door opens.

**What was missing.** Before: 0 of 68 ended (28 reached their last phase). After: 63. "Uses" is the number of missions
whose scripts have it; "stops" the number that stopped at it before (68 in all), then those that did once the rest was fixed.

| Missing | Uses | Stops | Now | Evidence |
|---|---|---|---|---|
| `set_activity_complete()` | 68 | 26 | the activity's completion: rewards, lifetime results (6). `end_game(30)` then ends it (7) 30 s later | live: 7 came 30 to 31 s after 6 in 36 of 39 activities (activity-host-sensors.md) |
| `sequence.is_done` | 67 | 0 (each wait ran out its 15 s) | over after the content's length, at once with nothing to play; unknown for a length of 0 | `0040d000`; `sequences.tsv`; 5.96 s for Restoration's first line, as D1 Reimagined's export has it |
| `interactable`: `import_only_bind` in `user_import`, `enable_all_players`, `is_active` | 29 | 20 | below | below |
| `squad_member.is_alive` | 26 | 12 | the squad's dead in that member's cell | below |
| `player_monitor` | 12 | 4 | the client's sense of it: anyone inside, how many | `00129a00` writes it; the volume's players and the eligible ones, counted |
| `object.delete_object` (did nothing, so doors stayed) | 12 | 0 | a new incarnation that is not present | `001238f0`: a sensed object goes only when a higher incarnation comes |
| rows: a group written as a number in the root (3), rows without their phase's name (3), `x_0` for `x[0]` (1) | 7 | 3 | found | rows.tsv |
| `range(a, b)` | 5 | 3 | as Python's | the scripts |
| timers (`reset`, `start`, `is_expired`) | 3 | 0 | kept by the host; nothing is sent, so no timer shows | the scripts' use |
| one encounter in several phases | most | 0, then 2 | one object: what one phase starts, the next can wait for | the scripts |
| `loot.get_count` | 2 | 0, then 2 | **unknown** | no layout or incident read for it |
| `squad_member.get_health_fraction` | 2 | 0, then 1 | **unknown** | the actor's sense has a fraction, but only of a body its own row placed; we place none |
| `trigger_group.activate` | 2 | 0 | **unknown** (nothing waits for it) | the control is known (`0012c920`), not which volume to name |

An `if` on something unknown inside a wait's condition held the script there, so `sleep_until_timeout` never ran out and
`a() or b()` never came to `b()`. The condition is unknown now, and is asked again.

**Objects a player uses.** The client keeps, per interactable, a flag "closed" and a player filter: who may use it is
(not closed) xor (the filter holds the player). The host sets them with the typed value `0x80802140` {mode, filter row,
stamp, latch} in the object row's command list; mode 1 is closed, 2 is not (`003c67b0`, `003c5550`). So `enable_all_players`
is mode 2 without a filter. On use the client sets a latch (`003c6c10`) and senses it in the object's component list as
`0x80802021` {used, stamp}, only when the row carries the command (`003c6f50`). It also reports incident 3569
(`interaction`) with the identifier of the object's definition (`003c60c0`, `0010ae10`; body `0x80802F35`, bit 303). The host
takes either. Of the 68 usable objects the scripts name, 66 are sensed, `pf_placement_button_ghost` (The Dark Beyond)
is only named, and the pod door of Fallen S.A.B.E.R. is neither (`objects.tsv`). Typed values decode as {type, value}
now; the type used to be dropped.

**Named squad members.** The host places no actor rows, so the squad makes a named member like any other body of its
cell, and its death is in the cell's tally: `sq_fallen_bouncedown_c`, killed in the Breach and sensed 1 dead, is one
cell with the named `vandal_blade`. `squads.tsv` has each actor row's squad and cell.

**Announcing an objective.** Bungie's own objective classes (alpha, `objective_begin`) set it incoming, sleep 2.0 s, then
play its sequence and wait for that. D1 Reimagined's classes leave the sleep out and wait up to 15 s for a sequence
that in 1,495 of 1,502 cases has nothing to play. With `is_done` right, the host keeps the 2 s itself.

**Which task a squad has.** The packages do not say: no squad definition names an objective. Of 4,314 placed squads
about 70% are in groups with several. A squad's own name does where it is also a task's (`sq_base_legionary_c`,
`base_legionary`), a 32-bit hash match, in one objective only: 417 squads. This is an **inference**. Checked against the 631
squads whose objective the raids' scripts name, it answers for 40 and is right for all 40. Choosing the objective by
words the names share was wrong for 27 of 171, so it is not done: the other squads get no objective in a group with
several, and stay where they spawn.

**Per mission.** Slice sets in the phases' order, `*` for a public bubble; what the scripts place and ask about.

| World | Activity | Index | Slice sets | Phases | Squads | Triggers | Uses | Monitors | Result |
|---|---|---|---|---|---|---|---|---|---|
| act_cosmo_m0_5_hangar | Restoration | 166 | *56 104 | 3/3 | 6 | 1 | 0 | 0 | ends |
| act_cosmo_m0_highway | A Guardian Rises | 164 | 112 24 96 104 | 7/7 | 30 | 5 | 0 | 0 | ends |
| act_cosmo_m1_dome_a | The Dark Within | 168 | *56 64 | 3/3 | 25 | 2 | 1 | 0 | ends |
| act_cosmo_m2_dome_c | The Warmind | 170 | *56 *88 72 | 5/5 | 33 | 1 | 2 | 1 | ends |
| act_cosmo_m4_dome_c | The Last Array | 172 | *48 72 | 4/4 | 34 | 2 | 1 | 0 | ends |
| act_cosmo_m6_rasputin | Siege of the Warmind | 209 | *48 144 136 | 4/4 | 8 | 2 | 0 | 0 | ends |
| act_mars_m01_valley | Exclusion Zone | 196 | 144 24 | 6/6 | 31 | 10 | 3 | 0 | ends |
| act_mars_m03_penthouse | The Buried City | 198 | *144 *48 0 136 | 8/8 | 39 | 17 | 1 | 0 | ends |
| act_mars_m05_warbase | The Garden's Spire | 200 | *144 160 *112 72 224 | 9/9 | 30 | 11 | 3 | 0 | ends |
| act_mars_m06_subway | A Rising Tide | 202 | *144 *8 96 176 | 8/8 | 39 | 14 | 1 | 0 | ends |
| act_mars_m07_lowergarden | The Black Garden | 204 | *144 *208 32 200 104 | 10/10 | 84 | 19 | 1 | 0 | ends |
| act_moon_m1_launchtubes | The Dark Beyond | 174 | 8 *48 24 | 9/9 | 48 | 3 | 3 | 0 | ends |
| act_moon_m3_lowercitadel | The World's Grave | 176 | *8 40 88 | 5/5 | 28 | 3 | 1 | 0 | ends |
| act_moon_m4_uppercitadel | The Sword of Crota | 178 | *8 *16 96 | 6/6 | 35 | 6 | 0 | 0 | ends |
| act_moon_m5_strength | Chamber of Night | 180 | *16 24 88 | 8/8 | 30 | 5 | 1 | 0 | ends |
| act_moon_m6_reactor | Shrine of Oryx | 182 | *16 96 104 72 | 6/6 | 71 | 18 | 1 | 0 | ends |
| act_moon_m7_selection | The Wakening | 211 | *8 80 | 5/5 | 4 | 4 | 0 | 0 | ends |
| act_venus_m01_engineering | A Stranger's Call | 184 | *160 24 *160 64 | 6/6 | 21 | 1 | 0 | 0 | ends |
| act_venus_m02_southern_tides | Ishtar Collective | 187 | 24 168 | 5/5 | 46 | 7 | 1 | 0 | ends |
| act_venus_m05_vault | The Archive | 189 | 24 0 208 | 5/5 | 45 | 4 | 5 | 1 | ends |
| act_venus_m06_ketch | Scourge of Winter | 191 | 24 48 88 | 5/5 | 53 | 16 | 0 | 0 | ends |
| act_venus_m07_northern_tides | Eye of a Gate Lord | 193 | 24 *32 168 104 | 5/5 | 31 | 8 | 0 | 0 | ends |
| cosmo_portal_2 | The Will of Crota | 79 | *88 72 80 | 8/8 | 122 | 20 | 0 | 0 | ends |
| mars_portal_1 | Dust Palace | 80 | *48 136 40 | 9/9 | 66 | 11 | 4 | 0 | ends |
| mars_portal_1_com01 | Dust Palace | 75 | *48 136 40 | 9/9 | 125 | 11 | 4 | 0 | ends |
| mars_portal_2 | Cerberus Vae III | 81 | *112 80 184 | 3/7 | 58 | 5 | 1 | 0 | `loot.get_count` |
| mars_portal_2_com01 | Cerberus Vae III | 76 | *112 80 184 | 3/7 | 128 | 8 | 1 | 0 | `loot.get_count` |
| mars_portal_3_com01 | The Undying Mind | 77 | 88 104 200 88 | 6/6 | 130 | 20 | 0 | 0 | ends |
| mission_beagle | The Walls Come Down | 389 | 88 16 56 112 | 7/7 | 36 | 4 | 0 | 0 | ends |
| mission_darksnow | The Coming War | 234 | 24 8 0 | 7/7 | 31 | 6 | 0 | 0 | ends |
| mission_deja | Lost to Light | 230 | 40 80 88 24 | 11/11 | 102 | 8 | 0 | 0 | ends |
| mission_destroyer | Summoner's Circle | 240 | *8 0 | 5/5 | 46 | 2 | 0 | 0 | ends |
| mission_elevator | Cayde's Stash | 241 | 16 8 | 5/5 | 35 | 12 | 0 | 0 | ends |
| mission_hound | The Plaguelands | 391 | 112 168 8 32 160 | 6/6 | 81 | 6 | 0 | 0 | ends |
| mission_mutt | The Iron Tomb | 395 | 40 136 48 152 | 9/9 | 84 | 4 | 0 | 0 | ends |
| mission_omen | Enemy of My Enemy | 254 | 8 96 152 | 6/6 | 54 | 6 | 0 | 1 | ends |
| mission_pact | The Ruling House | 216 | 120 152 32 | 5/5 | 36 | 2 | 0 | 0 | ends |
| mission_paradox | Paradox | 259 | 224 16 128 136 | 8/8 | 46 | 5 | 0 | 0 | ends |
| mission_pitbull | Download Complete | 393 | 40 136 0 | 6/6 | 39 | 1 | 0 | 1 | ends |
| mission_pug | King of the Mountain | 387 | 8 | 7/7 | 65 | 6 | 0 | 0 | ends |
| mission_pursuit | A Kell Rising | 214 | 8 48 184 | 5/5 | 49 | 10 | 0 | 0 | ends |
| mission_souvenir | Last Rites | 268 | 32 | 5/5 | 33 | 4 | 1 | 0 | ends |
| mission_toaster | Outbound Signal | 270 | *8 96 88 | 5/5 | 39 | 2 | 0 | 0 | ends |
| mission_topknot | Regicide | 273 | 8 152 0 136 104 | 10/10 | 62 | 6 | 0 | 0 | ends |
| mission_touchdown | The Dreadnaught | 275 | 128 72 8 | 6/6 | 23 | 8 | 0 | 0 | ends |
| mission_traitor | Queen's Ransom | 218 | *224 96 192 | 6/6 | 29 | 4 | 0 | 0 | ends |
| mission_turing | The Promethean Code | 277 | *88 128 | 6/6 | 8 | 5 | 0 | 0 | ends |
| moon_raid_1 | Crota's End | 15 | 16 0 32 | 6/6 | 188 | 29 | 0 | 16 | ends |
| quest_bonzo_dlc01 | Fist of Crota | 207 | 16 120 | 2/2 | 40 | 3 | 0 | 0 | ends |
| quest_infidel | The Silent Fang | 220 | *96 112 | 4/4 | 22 | 2 | 0 | 0 | ends |
| quest_safari | Wolves' Gambit | 223 | *80 16 128 | 5/5 | 32 | 3 | 0 | 0 | ends |
| quest_screw_dlc01 | Ritual of Sacrifice | 213 | 88 | 4/4 | 26 | 2 | 0 | 0 | ends |
| raid_epiphany | King's Fall | 160 | 72 16 64 32 144 120 | 1/9 | 6 | 1 | 1 | 0 | an interactable its script never enables |
| raid_promise | Wrath of the Machine | 380 | 168 192 184 176 72 | 3/10 | 147 | 28 | 0 | 11 | `squad_member.get_health_fraction` |
| strike_dolphin_dlc03 | The Will of Crota | 561 | *88 72 0 72 80 | 9/9 | 242 | 25 | 0 | 0 | ends |
| strike_kingpin | Blighted Chalice | 87 | 112 40 104 72 | 8/8 | 91 | 13 | 1 | 0 | ends |
| strike_lobster | The Nexus | 558 | *120 56 40 216 | 5/5 | 62 | 8 | 1 | 1 | ends |
| strike_oath | The Wretched Eye | 90 | 24 32 128 | 8/8 | 87 | 9 | 1 | 2 | ends |
| strike_overlord | Shield Brothers | 74 | *152 96 88 80 | 7/7 | 54 | 9 | 7 | 0 | ends |
| strike_oyster | The Shadow Thief | 555 | 24 64 56 | 8/8 | 119 | 21 | 0 | 0 | ends |
| strike_pandora | The Sunless Cell | 73 | *152 0 136 24 | 8/8 | 107 | 17 | 2 | 0 | ends |
| strike_reliquary | Fallen S.A.B.E.R. | 72 | *88 120 128 40 | 3/7 | 96 | 10 | 1 | 0 | the pod door: the client does not report its use |
| strike_starfish | Sepiks Perfected | 91 | *112 104 0 120 | 8/8 | 79 | 8 | 0 | 0 | ends |
| strike_tracker | Echo Chamber | 89 | *224 168 104 200 | 6/6 | 112 | 9 | 16 | 0 | ends |
| strike_turtle_dlc03 | The Abomination Heist | 92 | 24 96 40 112 | 6/6 | 92 | 16 | 0 | 0 | ends |
| venus_portal_2 | Winter's Run | 86 | 24 48 176 | 8/8 | 74 | 5 | 1 | 1 | ends |
| venus_portal_2_redux | Winter's Run | 88 | 24 48 176 | 8/8 | 131 | 6 | 1 | 1 | ends |
| venus_raid_1 | Vault of Glass | 12 | *224 16 128 136 144 | 10/10 | 209 | 11 | 0 | 25 | ends |

Every one of these rows is declared by the client in some slice set of its world, and every trigger's definition names a
volume (504) or a location (66). Not known: 43 placed squads have neither a spawn rule nor a spawn point in their definition
(32 in Paradox, 7 in the later Cerberus Vae III, 4 in Lost to Light), and where the client puts them was not read.
The two Cerberus Vae III scripts also wait for a named Phalanx before they place its squad; the Winter's Run one never placed
the cloud it waits for, which `missions/56578/venus_portal_2/bottom_cloud.es` does.

**Worth running first.** Chosen for private bubbles only (a mission that starts in a public one needs the public instance's
rows too, which D1 Reimagined found hard), few kinds of thing to go wrong, and, where noted, a whole run in the real
client by D1 Reimagined with every wait released by hand. None but the first has been run here.

| Mission | `D1_LAUNCH_ACTIVITY` | `D1B_START_SLICE` (start; further on) | Why |
|---|---|---|---|
| A Guardian Rises | 164 | none; 24, 96, 104 | its squads and triggers are seen working; 104 is the shortest way to a mission's end |
| Fist of Crota | 207 | none (16); 120 | two phases, squads and three triggers, nothing to use; D1 Reimagined ran it whole |
| Ritual of Sacrifice | 612 | 88 (needed: our table has no start) | one bubble, two triggers, 26 squads |
| The Ruling House | 216 | none (120); 152, 32 | three bubbles, two triggers, 36 squads |
| Exclusion Zone | 196 | none (144); 24 | the first with objects to use (three); D1 Reimagined ran it whole |
| The Shadow Thief (strike) | 556 | 24 (needed); 64, 56 | nothing to use; 21 triggers, 119 squads; D1 Reimagined ran its scripts whole |

`D1B_START_SLICE` at the region a mission begins in now starts at its first phase, also where a later phase comes back to
that region (The Undying Mind). It used to skip to that one.

## Not yet done

- The engine side: the native libraries the scripts import (`native.activitylib`, `native.bundlelib`,
  `native.spasahalib`) and the binding of `*_d_execute_impl` functions are in the executable; none of it is
  reconstructed.
- Retail 01.33: whether its packages carry the same scripts, compiled the same way, has not been checked here
  (the v44 research reported only fragments). Until it is, every alpha-to-retail difference is unknown, not
  absent. The alpha has no Cosmodrome scripts, so the prologue is not among them.
- No instruction has been executed; the listings are a disassembly, not a decompilation to Lua source.
