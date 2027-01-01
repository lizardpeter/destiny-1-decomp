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

## Running D1 Reimagined's scripts in the backend (P0033)

D1 Reimagined's `ps4/scripts/56578/<world>/es/<world>/` folders (third_party, GPL) are their own
scripts for build 56578, written from the content's row names and one live capture of each world
(their READMEs say what each part rests on): not Bungie's. `backend/src/script.rs` is our interpreter
for the subset of BullShcript those 101 folders use (every one loads; a test checks it): indentation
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
  check (the touchpad) did not fire on the bench. (The value was never in the frame then: "Waypoints and the progress counter".)

**Player triggers.** An incident names a row by a sensor client ref (type `0x808004B1`: u32 group,
the kind plus 1 in 7 bits, the index plus 0x8000 in 16 bits, MSB first). The backend finds them at
any bit offset of message 18 by the groups its rows are named by (as the tiger test harness does; D1
Reimagined reads a 3403's trigger at body bit 303). The 49-bit 3403 bodies seen every second before
were the incident's header alone (a u32 incident number counting up, then the submitter); a trigger
the player is in adds its ref. A trigger the client reports joins the scripts' `triggered` set, and
the host re-sends it with a new arming: at arming 0 the client reports it every second while the
player stands in it, and the live host answered the first report with a new arming (D1 Reimagined's
capture: 0x0707; a trigger fires at most once per arming).

Run (A Guardian Rises, 640x360, about 1 frame a second on the bench), walking the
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
  objective gives it to all its squads; `set_objective` and `set_task(name)` override. Most scripts write the name's hash
  (`"0x81B1F773"`), which the host used to hash again, so those tasks were never sent, and many of
  those hashes are of another task ("Stations", below). Our overlay scripts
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
row reference (none) and a command list. A moved device carries one device command (`0x8080279A`): three
channels {i32 moves, i32 snaps, f32 value}. The client (`005d33a0`) takes a value when the channel's moves rise,
and goes there at once instead of moving when its snaps rise too; channel 2 is the position (`005d2920`). So
`set_device_position` raises the moves and `snap_device_position` both. The host used to put the position in the
place of the snaps, on all three channels, and every door jumped open instead of moving. The grey barrier and
the garage's exit opened in the game with channel 2 alone. An object made carryable (`make_carryable`) has an
empty command `0x8080063A`, and its sense then names a carrier (`0x80800478`): D1 Reimagined's, not tried here.
The codec gained what that needed: typed values (kind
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
symptom for another cause). The host keeps sending the new rows until the client names one of them (in a
sense or a trigger's incident), per slice set and group. **Per slice set**, because a group's rows are spread over several:
992BB471 has rows on the highway and in the Breach. Counted by group alone, its highway rows stood for the
Breach's, the Breach stayed pending, and "Investigate the wall" never ended (a run stood on its marker). With it, a
walk from the highway went through to the rifle. A slice set the client loads again gets its rows again. Run (A Guardian Rises): pending cleared after
four traces, the client then sensed FC0E45A3, and the Breach's triggers reported: the hall's 103
and 105, the light-up 120-122. On 120 our `breach_lights.es` created the control, door and
gating-light props and moved the control and the gating lights to 1; the scripts went on through
Investigate the Wall and Find a Weapon to Go to the Graveyard, waking `sc_breach`, which placed the
Breach's squads.

**The grey barrier.** It takes the door lights; the channels do not matter (channel 2 alone, with them, opens it).
Two runs stood at the barrier, (408.6, -788.2): moving only the control and
the gating lights, first with channel 2 alone (D1 Reimagined's F52 reading), then with every
channel (stamp, position, position) as in their F41. The third moved the door lights too, as the
01.24 reference's activation (JOIN210) and their activation step (`agr-b-activate-c.txt`) do: the
barrier opened, the walk reached the rifle, its trigger 992BB471/29/35 reported, and the Breach's
east triggers (108-110, 118) and 3C2F5ED5/29/48 followed. The player has the imported character's
own pulse rifle, so the starter rifle's drop is not needed to go on. Not seen: Fallen (no squad
reported members, no kills); the walk stuck at the corridor's north turn near (466, -807), where
D1 Reimagined's route needed hand alignment too.

**Starting further on.** `D1B_START_SLICE=<slice set>` (research, P0100) starts the player in that slice
set, and the scripts go from their first phase, which waits for the player, to the first phase of that region: 24 the
Breach, 96 the graveyard, 104 the hangar. The walk from the highway to the Breach took 45 minutes on the bench.

**The script console.** `D1B_SCRIPT_CONSOLE=<file>` (research): each line added to the file while a mission
runs, `<encounter or phase>: <statement>`, runs there as if the script had it, and the log has what came of it: `abyss_crossing:
sq_ogres.kill()`, `bridge_crossing: segment_seconds = 1`. `phase00: obj_s1_phase00_m1._player_trigger.enter()` is taken for a player who walked there (a `player_monitor` has it too); `root:
c_lifetime_script_utilities.get_lifetime_sensor().move_party(152)` takes the party to another slice set.

**The mode of a launch.** `D1_LAUNCH_ACTIVITY` used to hand the game a selection of zeros, so every activity ran in the mode of
activity 0 ("social") and without its own mode's rules. It now fills the selection with the type's own defaults (`000e6730`),
as the game's menus do, and a raid runs in the raid's mode.

**Kills.** An envelope whose chain names `kill` (1825; it follows `any_kill`, 734) and not
`player_died` (2079) is the reporting player's kill, as D1 Reimagined read a PvE capture. The host
calls `rewards::activity_event` for it. The body (`0x80803021`, `ah::kill_report`) says who, whom and with what: see
[investment.md](investment.md), "Kills". The player's own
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
  Seen here: with both moved, the player walked out through the garage's exit. Not seen: that it was shut before.
  Their later runs opened it with prop 3 alone, but in the packages prop 3 (`o_breach_cables`) is a hanging cable at
  (535, -816, 28), 180 m away. Prop 2 (`o_breach_doors_exit`) has the model of `o_breach_doors_lights`, which opens the
  grey barrier here, and the same turn: the barrier's offset from the one puts the other's door at (415, -685, 8),
  on the way out of the garage.

**The Fallen's entrances** (`bundle_fc0e45a3.es`, ours): 17 members of 13 squads are placed by their own rows with one order, `scripted_sequence(<action>)`:
`fallen_drop`, `act_fallen_intro_vandal_drop`, `act_fallen_vault_left`, `act_fallen_vault_right`, `act_fallen_intro_grate_climb`. Which member has which is the table
in D1 Reimagined's `d1-breach-waves.py`. **Seen in the game** by the bodies' heights in their first five seconds: the drops fall 4 to 6 m, land low and stand up;
the Vandal swings down from 23.1 to 18.1; the grate's Dreg comes up from 13.6 to 15.6; the garage's five come from above and the exit squad and door followed their kills.
Then they go to their tasks. Not judged: how the vaults look.

The tripmines, the loot chest and the starter rifle are done, below.

**The waves in the game** (`D1B_START_SLICE=24`): each squad came on its own trigger, in the order 108, 110, 111, 112, 114, 115,
116, 106, 107, also after four deaths. The test program did not win the garage fight, so the last squad and the door came at
the 300 s limit (2026-12-27: it did win, and one kill before the last brought them; below). Through the exit, `pt_exit` (119) fired, slice sets 96 and then 104 loaded with their rows bound, and the
graveyard phase placed its six squads.

**The tripmines** (`breach_tripmines.es`). Made at rest and moved to 1 on 104, 0.2 s apart, as a live host did. In the game
the red beams cross the corridor. They were lit before 104 had fired too, so here the position is not what lights them,
against D1 Reimagined's reading; why is not known.

**The loot chest** (`breach_chest.es`, `loot.rs`). `o_chest_primary_weapon` (prop 7, (535, -737)), made as the mission starts. Seen in
the game: opened, the client reports 1851 with 1131 (`tutorial_weapon_special`), and the host gives the class's special weapon
(Preacher Mk. 20, Calcutta-LR2 or Tengoku FR2; the Warlock's is inferred), once a run.

### A Guardian Rises fought through, 2026-12-27

A new Titan at level 2 with the Khvostov, a program walking, aiming and firing (drawing switched off, 12 fps), in three starts: 24, 96 and 104.

- **The Breach:** 108, 110 to 112, 114 to 116, 106 and 107 each brought their squads, across a dozen deaths. The garage was won: the exit squad and the doors came
  with the kills, not at the limit. Then `pt_exit`, 96, the Divide.
- **The Divide stood still (B0363).** The phase waited until all six squads were dead. A player who runs past some reaches the doorway the marker shows, and nothing
  happened there. The phase's own trigger in it (row 29/39) is named `pt_obj_backup_adv`, "objective backup advance". `act_cosmo_m0_highway_mission5.esp`
  (ours) goes on at either. Seen: through the doorway with two squads alive, the hangar's phase begins.
- **The hangar:** "Find the ship", then "Clear out the Fallen": both squads killed, the activity completes, rewards, the outro played to its end, results 30 s later.
- D1 Reimagined's notes say of many missions' triggers "declared and not waited on". Others may hold a player up in the same way; not checked.

### The public areas

A patrol, and a strike's or raid's way in, is a public area with a host of its own (instance kind 2) beside the mission's (kind 1), on
another connection. Three things follow from it (B0387, B0390):

- **Who lives there** is in D1 Reimagined's six `ambient_<world>` folders, a file per bundle. An area's host runs the folder that has a
  bundle of the slice set it stands for (`script::ambient_dir`). It places the squads, flies the dropships and begins the public events.
- **Each row has one host.** The rows the areas' scripts name are the area's, unless the mission's own scripts name them too; the rest are the
  mission's (`script::area_rows`, `ah.rs` `ours`). A row that the second host sends as idle has generation 0, and the client puts the squad away.
- **What happens there** the client reports to the area's host alone: that the player has come, triggers, things used, kills and deaths. The
  mission's scripts, quests and wipes need them, so the area's host hands each report on (`tell_mission`, `read_inbox`).

With several players in an area, each player's connection has its own run of the area's scripts; that was not tried. In the Devils' Lair's
Rocketyard the residents fight each other: such a kill has another body, `0x80803023`, and pays nobody.

### D1 Reimagined's scripts of 2026-12-27

Their copy (c3de6033) replaces that of 2026-12-23, but for the three raids. Those were written anew, King's Fall with commands per player (`next_user`,
`holder`, `announce`), and ours for Crota's End and King's Fall go with the older files: `p3n1cillin__d1reimagined-source__4c6d3229`. The patrols' scripts `patrol_*` are in
"The patrols' beacons" below. All others run to their end in the audit. What the new ones needed:

| Command | Here |
|---|---|
| `area_entered()`, `area_passed()` | some player has been in a slice set that loads the row's group; every player is in one or beyond, in the order in which the party first came to them (`ah.rs`, `tell_areas`) |
| `was_away()` | nobody is in the squad's area. (Their scripts stand still then and see the pause; ours go on.) |
| `everyone_standing()` | nobody of the party is dead |
| `cue_start()`, `cue_stop()`, `cue_mask(n)` | as `start`, `stop` and `set_switch_mask`, once a mission: the recorded lines and music, now in 245 of the files |
| `is_over()` of the lifetime | a script has called `end_game()` |
| a `device` with a row of its own (kind 22, `0x80803217`): doors, bridges, lifts | three channels {f32, i16 stamp, bool snap}; the client (`004040f0`) takes the first as the position when its stamp has risen |
| `int n = 0` inside a function, `//`, arrays of numbers, a file that names its own root | as written |

Still without effect: `hop_on` filters, temperaments, object filters, `loot`, `kill_incident_listener`.

**In the game** (A Guardian Rises from the Breach to the hangar): every wave and the garage as before; the Ghost's lines start at their moments (O1 to O5); past
the Fallen of the Divide and through the doorway the hangar's phase begins. The device rows and the other missions: not seen in the game.

### The patrols' beacons

A patrol's mission host runs D1 Reimagined's `patrol_<world>`: the Cosmodrome (`deltas`), the Moon (`accel`), Venus (`shat`) and Mars (`plains`). One
phase without an end. In the public areas a beacon is two objects at one place: the post (the area's host has it, `ambient_*`) and the
terminal a player uses (the mission's host, a bundle for each area). Each of the 57 terminals gives its missions in turn: kill, collect, VIP,
survey, scan, race and Taken hunt; a hidden one starts by itself. One mission at a time. What is theirs and what comes from a capture, each
folder's README says. What the host needed for them:

| Command | Here | Evidence |
|---|---|---|
| `enable_all_players`, `disable_all_players` of an object never created | it is there from then on; each later arming has another number, and closing it forgets its use | their beacons, seen in our game |
| `set_icon(18, n)`, `show_marker` | the marker command `0x80802BA1` beside the object's others: {shown, filter, kind, faction, number, two distances}. Kind 18 is the beacons', its number the kind of mission | the client's reader `003c89f0`; seen in our game |
| `set_patrol(n)`, `set_directive(n)`, `show_complete()` of an objective | `+0x2C4`, `+0x0c` and mode 4 | `0040b01c`, `0040ae20`, `00991cb9` |
| `loot.enable`, `disable`, `get_count` | the loot row (kind 35, `0x80802317`: on, none, a number that takes away what lies about); a pickup is counted when the client's incident (1851, 3642) has the row's identifier, which is in its definition (`loot.tsv`) | `00406320`, `003f6970`; **a pickup was not seen yet** |
| `player_trigger.forget`, `disable` | as written; off is {false, 0} | the race |
| `place(n)` of a squad | n bodies over its cells; placed again it comes again | `squads.tsv`: these have one cell |
| `is_away`, `clear` of a squad | its area was left; put away | `tell_areas` |
| `enemy_kills`, `emotes`, `orbs_made`, `missions_dropped`, `user_class` | the client's incidents, from the public area's host too | kills: seen |
| `announce_incident(hash)` | message 18 with that incident and a body of the head alone (`0x8080056F`: a number, kind 2, our id). The announcer speaks when that id is of the host the player is with (`0024a500`) | seen: the line's subtitle came |
| `pay_patrol_mission` | reputation with the Vanguard (progression 193), Glimmer, experience; then `bounty_complete` with the mission's own incident about the player (`0x8080048C`) | the numbers are D1 Reimagined's; not seen in the game |

**Seen in the game** (2026-12-31, Linux, software rendering, a test program moving the player):

| patrol | the beacon | the mission it gave | enemies |
|---|---|---|---|
| Cosmodrome | (-33, -759), with its marker | NEW MISSION, the announcer, "Shock cores captured" with its counter | Fallen and Shanks; 3 of the 29 squads the first two areas place have no task, all dropships (19 in a run of 2026-12-28, whose log is not kept) |
| Moon | (-315, -357) | NEW MISSION "Patrol the Moon", then the Fallen's drops ("Temper cloth collected"): a Vandal killed, his drop picked up, 1 of 5 | all 13 squads of the first area came alive, each with its orders |
| Venus | (-457, 106) | NEW MISSION "Patrol Venus", "Focusing lenses collected" 0% | none at the landing place, a private area. Started in the public area itself (`D1B_START_SLICE=160`): all 6 of its squads came alive, each with its orders. The way there on foot was not found by the test program |
| Mars | (731, -422) | NEW MISSION "Patrol Mars", drops of Vex (none was met) | all 18 squads of the first area came alive; a Phalanx killed the player, one Cabal was killed. `sp_encounter_simple_crater_flat` has no task, as its objective has none |

**Not seen**: a mission finished and paid. The audit
(`a_patrols_beacons_give_every_kind_of_mission`) has all eight kinds given, done and paid on each of the four planets.
The Plaguelands and the Dreadnaught have no such scripts.

### The end of A Guardian Rises, seen in the game

Run from the hangar (`D1B_START_SLICE=104`) to the rewards screen on 2026-12-23, with a test program aiming and moving the player:

- "Find the ship" shows its marker, on the radar and in the world. Its trigger is the hall before the ship (z 4.6 to 10.6), not
  the ship itself. Then "Clear out the Fallen" shows, and squads 11 and 12 come (three Fallen; one more and two Shanks).
- When both have fallen by the scripts' shared wait, the activity completes: rewards paid, lifetime 6 (the HUD counts "Mission end").
- **The outro is in a slice set of its own.** `pf_105_cto` (992BB471/6/29) is declared in 105 only; the hangar is 104. The host used to set
  a row nobody had, and the script waited for good. Now a cinematic the client's set does not have moves the group to the set
  that has it (the region table's request, 1 then 3), and plays when the client reports being there. It played whole and the client
  reported it finished (891). After one in the middle of a mission the group goes back.
- 30 s later lifetime 7 opens the client's ACTIVITY REWARDS, with the Guardian's kills, precision kills and deaths.
- **The table** is the scoreboard row (kind 15, `0x808008D0`, `backend/src/scoreboard.rs`), sent before the lifetime goes to results.
  Precision kills stay 0: the client's kill incidents name none. The Guardian's level shows 0 and both reward places
  are empty.

### The Devils' Lair, driven to its end in the game

2026-12-31, Linux, software rendering with drawing off, activity 78. A driver on the script console stood in for the player: each player trigger was
taken as entered, the party was moved between the slice sets 152, 16 and 168, and each squad was killed about 8 s after the client had
reported it. So this shows the script, the spawns and the end, not a fight and not the way there.

- All phases (00 to 07) came in order. Every squad the script waits on was reported by the client: the Walker (`sq_tank`), the three
  waves at the refinery, the guards, Sepiks Prime (`sq_bossbattle_boss01`). Only `sq_fallen_shanks01` never was; nothing waits on it.
- The refinery's console was not used: the scan began by the script's own limit of 180 s.
- After Sepiks: "activity 78 completed; rewards granted", the lifetime went to 6, 30 s later to 7, and ACTIVITY REWARDS came up.
- Not checked: the way on foot, whether the doors and laser webs let a player through, the fights by shooting.

### The starter rifle (`backend/src/loot.rs`)

A new Guardian has a subclass and no weapon; the Khvostov in the Breach is the first. When the mission's script makes
`o_weapon` (992bb471/4/6), the host owes the character the rifle and announces it.

**Seen in the game**, from the mission's start: the wall's trigger (992BB471/29/34) ends "Investigate the wall", the drop lies
at (410.6, -794.4, 17.7), and walking onto it picks up the Khvostov 7G-02. The Guardian of that run already carried a primary
weapon, so that it is put into an empty hand is tested only without the game. "Get a weapon" now ends when the player is
there (29/35, or after 300 s) instead of 3 s after the rifle is made (`act_cosmo_m0_highway_mission3.esp`, ours).

- **The record.** The active character's `+0x3E90` (`0x80801701`) holds 64 pending records of 0x38 bytes: item row (-1 unused),
  quantity, source kind, nonce {{key, id}, word}. `00588e20` makes the items of kinds 3 and 5.
- **The announcement.** Incident 1851, body `0x80800CB6`: the nonce, the addressee, a position, a bubble. `00589e80` queues it, and
  `005896a0` makes the item when a record has the same nonce and the bubble is the player's (`0012d700`: slice set / 8). The
  bytes are the ones D1 Reimagined recorded for this drop, bit for bit, with our own nonce and host id (a test).
- **The claim.** Walking onto it sends 0x259; the answer is a status and the nonce. The record goes, the item comes, worn if its
  slot is empty, and the flags its slot asks for are set (2503, the primary slot), all in one profile, pushed at once with
  the peer view.
- **Ours, not read anywhere:** a character gets it once; not picked up, it is there again in the next run with the same nonce;
  with no room it goes to Lost Items; a claim of no record is answered as if it were fine, because no failure status is known.

### Audit: every mission's scripts without the game (`backend/src/audit.rs`)

The 95 missions among the 101 script folders (six are the ambient squads of patrol areas) run in a test, in half a minute, against a simulated client: the player is ready after a
second, enters every trigger and volume a script asks about, uses every object that is there, enabled and able to
report it, sees each placed squad and kills it, and watches each cinematic. The simulation tells the scripts only what
the host can learn from the client; what the host cannot know stays unknown. Time is simulated by a `Stage` under the
interpreter; the backend runs the same code on real time.

- `cargo test --release` runs `every_mission_runs_to_its_end_but_the_known_ones`: 94 missions must end, and the one below
  must be the only one that does not.
- `cargo test --release audit_of -- --ignored --nocapture` prints the tables. Each mission also runs a second time with
  unknown waits taken as met after 10 s, only to list what it would need later.
  `D1B_AUDIT_WORLD=<world> ... trace_of` prints one mission's run; `D1B_AUDIT_ROWS=<file>` writes the rows it asks about.

**This is a test of the scripts and the interpreter, not of the game.** It says that nothing in the host stops a mission.
It does not say that the player can walk the route, that a squad has room to spawn, or that a door opens.

**The snapshot of 2026-12-23.** D1 Reimagined's scripts had grown from 68 folders to 101 and nearly every old one had
changed. With the interpreter as it was, 5 of the 101 ended; now 94 of the 95 missions do (89 before members had their own rows). What the newer scripts needed:

| New in the scripts | Now | Evidence |
|---|---|---|
| A shared wait on squads: `was_reported_alive`, `held_down(s)`, `count_at_firing_area`, `has_report`, `reports_flowing` | from the client's senses. Alive and dead go by the dead (`squads::Life`), so a squad walking to another area is not taken for a dead one, which their count of `+0x0C` can do | "Squads that seem to vanish" |
| `alive_count()` before the client's report | all the bodies a placement asks for; 0 for a squad nobody placed. It was unknown | D1 Reimagined's "placed roster" |
| Buttons for "the players with an activity flag" | raising the flag opens the object for everyone, clearing it closes it (mode 1). The filter's and the flag's rows are not sent. A flag bound to an object's identifier is shared by every script that binds that identifier | `003c67b0`, `003c5550` for the modes; the flag's meaning from the scripts |
| `player_trigger.reset()` | the first keeps an entry from before it, a later one asks for a new entry | D1 Reimagined: the client reports a volume on entry, armed or not |
| `object.is_alive()` | the object's sense, `+4`, for the incarnation last made | `00123db0`: it exists, and not `00240100` |
| `respawn()` of a squad never placed | places it | the Vault of Glass's scripts bring squads so |
| `drop_squad()` by a dropship or a storm; `is_dropping()` | the carrier's own row lets the squad go; placed where it spawns when no carrier stands | "Named members and carriers", below |
| Uses counted by identifier (`interactable_incident_listener`) | the used objects with that identifier | `objects.tsv` |
| The root's own rows, several root scripts, fields of other phases, `restart`, `kill`, `is_finished`, `break`, list items, lines continued in brackets, comparing rows, `mathlib`, timers without a row | as written | the scripts |

Added for the Vault of Glass: timers with a rate (`activate`, `stop`, `set_rate_multiplier`, below 0 back up to their length),
`max_count`, tasks by number, `len`, `snap_device_position`, objects that are carried, and `incident_listener` (counts the
client's incidents by the hash of their name).

Asked for and not done: effects (`hop_on`), checkpoints (`insertion_point`). (Waypoints, progress counters, trigger groups, and
dropships and other members by their own rows: done since, below.)
None of these holds a mission that ends here, but a player will see that they are missing.

**What was missing in the first snapshot (68 folders).** Before: 0 of 68 ended (28 reached their last phase). After: 63. "Uses" is the number of missions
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
| `squad_member.get_health_fraction` | 2 | 0, then 1 | the member's own sense, for one placed by its own row | "Named members and carriers", below |
| `trigger_group.activate` | 2 | 0 | done since: "Sequences that stop or switch, and trigger groups" | `0012c920` |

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

**Which task a squad has.** The packages do not say: no squad definition names an objective. The scripts now give 2,284
squads an objective, most without a task. A squad's own name says one where it is also a task's (`sq_base_legionary_c`,
`base_legionary`), a 32-bit hash match, in one objective only; the host uses it where the scripts give no task, unless they
gave another objective. This is an **inference**. For 213 of those squads the name says an objective, and for 212 it is the one the
script gives (the other: `sq_pike_b` in The Dark Beyond). That shows two readings of the packages agreeing: D1 Reimagined's
objectives are mostly their generator's, not the original scripts'.

**Per mission.** Phases begun, and how it goes.

| World | Phases | Result |
|---|---|---|
| act_cosmo_m0_5_hangar | 3/3 | ends |
| act_cosmo_m0_highway | 7/7 | ends |
| act_cosmo_m1_dome_a | 3/3 | ends |
| act_cosmo_m2_dome_c | 5/5 | ends |
| act_cosmo_m4_dome_c | 4/4 | ends |
| act_cosmo_m6_rasputin | 4/4 | ends |
| act_mars_m01_valley | 6/6 | ends |
| act_mars_m03_penthouse | 8/8 | ends |
| act_mars_m05_warbase | 9/9 | ends |
| act_mars_m06_subway | 8/8 | ends |
| act_mars_m07_lowergarden | 10/10 | ends |
| act_moon_m1_launchtubes | 9/9 | ends |
| act_moon_m3_lowercitadel | 5/5 | ends |
| act_moon_m4_uppercitadel | 6/6 | ends |
| act_moon_m5_strength | 8/8 | ends |
| act_moon_m6_reactor | 6/6 | ends |
| act_moon_m7_selection | 5/5 | ends |
| act_venus_m01_engineering | 6/6 | ends |
| act_venus_m02_southern_tides | 5/5 | ends |
| act_venus_m05_vault | 5/5 | ends |
| act_venus_m06_ketch | 5/5 | ends |
| act_venus_m07_northern_tides | 5/5 | ends |
| arena_champion | 3/3 | ends |
| cosmo_portal_1 | 8/8 | ends |
| cosmo_portal_2 | 8/8 | ends |
| mars_portal_1 | 9/9 | ends |
| mars_portal_1_com01 | 9/9 | ends |
| mars_portal_2 | 7/7 | ends |
| mars_portal_2_com01 | 7/7 | ends |
| mars_portal_3 | 6/6 | ends |
| mars_portal_3_com01 | 6/6 | ends |
| mission_beagle | 7/7 | ends |
| mission_darksnow | 7/7 | ends |
| mission_deja | 11/11 | ends |
| mission_destroyer | 5/5 | ends |
| mission_elevator | 5/5 | ends |
| mission_fireworks | 3/3 | ends |
| mission_hound | 6/6 | ends |
| mission_marathon_hunter | 4/4 | ends |
| mission_marathon_titan | 5/5 | ends |
| mission_marathon_warlock | 4/4 | ends |
| mission_memory | 5/5 | ends |
| mission_microwave | 3/3 | ends |
| mission_mutt | 9/9 | ends |
| mission_omen | 6/6 | ends |
| mission_pact | 5/5 | ends |
| mission_paradox | 8/8 | ends |
| mission_pitbull | 6/6 | ends |
| mission_pug | 7/7 | ends |
| mission_pursuit | 5/5 | ends |
| mission_research | 4/4 | ends |
| mission_souvenir | 5/5 | ends |
| mission_toaster | 5/5 | ends |
| mission_topknot | 10/10 | ends |
| mission_touchdown | 6/6 | ends |
| mission_traitor | 6/6 | ends |
| mission_turing | 6/6 | ends |
| mission_word | 6/6 | ends |
| moon_portal_2 | 6/6 | ends |
| moon_raid_1 | 6/6 | ends |
| pvp_city_defense_carbon | 1/1 | ends |
| quest_apollo | 7/7 | ends |
| quest_bonzo_dlc01 | 2/2 | ends |
| quest_helium | 1/1 | ends |
| quest_hydrogen | 4/4 | ends |
| quest_infidel | 4/4 | ends |
| quest_lithium | 3/3 | ends |
| quest_nightcrawler | 3/3 | ends |
| quest_nitrogen | 2/2 | ends |
| quest_oxygen | 4/4 | ends |
| quest_paper | 5/5 | ends |
| quest_peekaboo | 3/3 | ends |
| quest_radium | 3/3 | ends |
| quest_rock | 6/6 | ends |
| quest_safari | 5/5 | ends |
| quest_scissors | 5/5 | ends |
| quest_screw_dlc01 | 4/4 | ends |
| raid_epiphany | 9/9 | ends, with our `raid_epiphany_statue_lock.esu`: theirs never opens the statues to the players |
| raid_promise | 10/10 | ends |
| strike_dolphin_dlc03 | 9/9 | ends |
| strike_kingpin | 8/8 | ends |
| strike_lobster | 5/5 | ends |
| strike_oath | 8/8 | ends |
| strike_overlord | 7/7 | ends |
| strike_oyster | 8/8 | ends |
| strike_pandora | 8/8 | ends |
| strike_reliquary | 7/7 | ends. The pod door has no name and is not sensed: an unnamed use counts for the one such object that is open, which nobody has seen in the game |
| strike_starfish | 8/8 | ends |
| strike_tracker | 6/6 | ends |
| strike_turtle_dlc03 | 6/6 | ends |
| strike_vampire | 8/8 | ends |
| venus_portal_1 | 5/5 | ends |
| venus_portal_2 | 8/8 | ends |
| venus_portal_2_redux | 8/8 | ends |
| venus_raid_1 | 5/10 | `D1B_AUDIT_HOLDS=1`, a party that stays on its plates: up to the Templar, whose shield is an effect (`hop_on`) the host does not send |

Of the first snapshot: every row its scripts ask about is declared by the client in some slice set of its world, and every
trigger's definition names a volume (504) or a location (66). Not known: 43 placed squads have neither a spawn rule nor a spawn point in their definition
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
| Ritual of Sacrifice | 612 | none (88, from its script) | one bubble, two triggers, 26 squads |
| The Ruling House | 216 | none (120); 152, 32 | three bubbles, two triggers, 36 squads |
| Exclusion Zone | 196 | none (144); 24 | the first with objects to use (three); D1 Reimagined ran it whole |
| The Shadow Thief (strike) | 556 | none (24, from its script); 64, 56 | nothing to use; 21 triggers, 119 squads; D1 Reimagined ran its scripts whole |

Where neither a capture nor the packages say where a mission starts, the host now takes the script's own `@start_slice`.

`D1B_START_SLICE` at the region a mission begins in now starts at its first phase, also where a later phase comes back to
that region (The Undying Mind). It used to skip to that one.

### Stations: where a squad's task sends it

A task holds firing area sets (kind 42), a set holds areas (kind 41), and an area has two corners and an outline.
`tools/packages/stations.py` reads them all: `stations.tsv` has the areas of each of the 8,182 tasks (28 have none) and
`spawns.tsv` the spawn points of 7,380 squads (the others come by a rule). The names of tasks are words that the names of
squads share, so they can be found by trying: all 31 of Crota's hall were (`right_knights_engaged`, `center_stage_initial`).

**Without a task** a squad has no firing area and its members may never leave the place they were made in. Crota's
`sq_acolytes_center` stood in its closet, behind a curtain that lets no shot in; and since a spawn point takes one body
within 2 m (`001772a0`, `00177320`), the Swordbearer, who comes from the same point, could not come back either. So a
squad now gets, in this order (`squads.rs`):

1. where the script gives a hash or nothing, what the original gave it (`recorded`): D1 Reimagined's `known-orders.tsv`, 3,224 squads, 2,309 of
   them from captures of the live servers; for 133 that is no objective, for a few an objective without a task;
2. the task that has its whole name (`task_of_its_name`), where a script gives a hash;
3. what the script says (`task_meant`);
4. the words of its name in their order, some left out: `sq_acolytes_right_hall_initial` has `right_hall`
   (`task_in_name`). Where scripts name the task too, 459 of 557 agree;
5. in a public area the objective's first task: in the recordings of those squads it is the one 178 times in 289;
6. the nearest task, if the squad comes into being outside all of them (`task_by_place`). That is a guess: it is the
   script's own in only 28 of 100.

Of 5,580 placements in the audit 1,170 still have none (1,829 before): 584 come by a rule, the rest inside a station.

**The hashes in D1 Reimagined's scripts are often the name before.** `sq_gate02_sniper02` is told `0xEF2A3799`, which is
`gate02_sniper01`. Such a hash is the name at the task's index + 1 of the objective's list; that is the task's own name
only until the first name that no task has (`objectives.tsv`, `unused`: 265 objectives have such). Others of their hashes
are the task's own. The evidence, where the two readings differ: a task with the squad's own name says the first in 32
cases, the second in 10 and neither in 3; the squad's spawn point is nearer to the first in 102 and to the second in 49.
Of the 44 hashes that no task has, the first reading leads within 20 m of the spawn point in 42. So for a squad not yet
placed its own name decides, then the nearer of the two. The tasks nobody could send went from 87 to 11.

**Seen in the game** (Crota's hall): the two hall acolytes walked from their closets to (-687, 759) and (-682, 810), inside
`right_hall` and `left_hall`; the center one came out; the Swordbearer waits by the chalice until somebody comes in.

### Crota's End, seen in the game

Activity 15, one player, on a bench that draws about two pictures a second. All six parts, but not in one run: from the
start to the Abyss, from the Abyss to the hall behind the Bridge, and from the hall, Ir Yut and Crota on, each begun with
scripts cut down to it. The test program is jumped to places it cannot walk to and kept alive, and most enemies fell to
the script console (below), not to shots.

- **The world did not load** before: the host gave slice set 0 to all 15 bubbles, and only 0, 2 and 4 have one. Bubbles
  without slice sets are -1 now (`absent_bubbles` in `activities.tsv`; 47 of 165 worlds have some).
- **The Hellmouth.** Since 2026-12-31 the bridge is built as the original does it (D1 Reimagined's reading of a capture): its eight pieces are made at the
  start without power (the device's first channel: a piece without it is not seen), from the plate on they get it one after the other, 4 s
  apart, and then all go to position 1, which gives them a floor. Before, ours made a piece a second with its device at 1 and its power left alone
  (B0389, B0422). Seen on 2026-12-31: plate and bridge lit, the eight
  pieces in one line from (-65, 55) to (-12, 10), and the player walked over all of them (the script console took the plate as entered). The Abyss's and
  the Bridge's are built the same way; those were not seen since. The jump killed the player ("Misadventure") until the phase's own kill
  volume was switched off with the bridge (`moon_raid_1_mission1.esp`, ours).
- **The Abyss** loads during the fall, and the party lands by the torches. Its triggers bring Thrall; the ground around the
  plate, held, grows the bridge a piece at a time; over it the gate opens, and in the light behind it the next part begins.
  D1 Reimagined's encounter could not be finished: it wants somebody on the bridge before it raises the plate that builds
  it. `abyss_crossing.es` is ours.
- **A piece of a light bridge has no floor** until its device is at 1: created alone it shows, and one falls through it. The
  Abyss's gate and the door behind the Bridge are devices too (`no_exit_door`, `o_door_device_controller`: 1 is open).
- **From the light to the Bridge** no way in the world leads: the host moves the party with the client's own teleport request
  (`move_party(32)`, ours; it does nothing for a party that is there or is not anywhere yet).
- **The Bridge** (`bridge_crossing.es`, ours; theirs wants crystals on the far side before the bridge). The plate builds it, the
  Swordbearer comes down the steps, his sword carries one over, and the far side's waves and the two Gatekeepers end it.
- **"Bane of the Swordless".** Who goes over the edge of the far side without the sword dies of it, by the name of Crota. It is
  the map's: the volume `tv_far_side_hop_on` has that effect from the start, and its far edge lies in the hall behind (y 733),
  where it killed too. So the script switches it off when the Gatekeepers are dead (`to_far_side_hop_on.deactivate`), and
  the later phases again, for a party that starts there.
- **The hall and Ir Yut.** The hall is D1 Reimagined's. Ir Yut stands in the room above the way in with a Shrieker at each side
  ("Ir Yut, the Deathsinger", 2,500 health), fights once she is shot, and died of a shot (her health brought down by the test
  program). `council_deathsinger.es` is ours: theirs wants the left hall entered before the right one. She did not sing in
  the two minutes she was watched, and nothing of ours ends her song (the Liturgy of Ruin).
- A Shrieker's death blast kills who stands near, also when the console killed it.
- **Crota's hall.** The glyph on the balcony starts it. Crota and all eight squads stand; he has his name, bar and shield,
  and kills with his sword. The ogres came when the (stand-in) enrage timer ended.
- **The client has the sword fight itself.** The squad `sq_knights_red_center` is the Swordbearer. Killed, he drops the relic
  ("Pick Up Relic", a marker, "has picked up the Sword"), it is held in third person with its timer, triangle drops it.
  Their script places him once; ours brings him back 60 s after his death (`finale_crota.es`; the time is a stand-in), and
  a second one came out of the closet and fought.
- **Only the relic can kill Crota.** His health is 22,500 and his shield 750. Shots take from the shield (2.2 at 90 m),
  which fills again. Broken, it stays down a while and comes back full. With the shield held at 0 by the test program,
  shots took nothing from his health; one slam of the sword took 12.3% of it.
- **The relic did not strike** at first: the loadout named no abilities, so the Guardian had no melee, grenade or super
  either ([backend-accounts.md](backend-accounts.md), "The loadout's abilities"). It does now (R2 is the slam).
- **The end.** Crota was killed with the sword (his health brought to 10% and his shield held at 0 by the test program):
  he broke apart, "Mission Complete, Crota's End" came up, the activity paid (an item, 250 Glimmer, 2,500 XP) and after
  30 s the game went to the rewards screens.
- **A wipe** starts the fight again, above the hall ("Wipes and respawn points", below).
- **Its sound.** The raid's bundles have no spoken line: five cues of music (`moon_raid_1_audio`) and the Hive's cry before a wave. We never started
  them; `moon_raid_1_audio.es` (ours) does, at the moments and with the switch masks of that capture.
- Not known: what moves Crota to the windows (`position_1`, `position_2`), and whether he kneels when the shield breaks (he did
  not when one shot broke what was left of it).

A body's damage component is found through `026897f8` (stride `02689800`): its sections' fractions from `+0x2F8`, their
largest values in the definition, health at `+0x310` (`004f61b0`, `0050e800`, `0050eb70`).

### Wipes and respawn points

A phase marked `@hard_wipe` is a darkness zone (32 phase files): nobody comes back by themselves, and when all are dead the
phase begins again. **Seen in the game** in Crota's phase, activity 15, one player: the death ("Waiting for ally to revive
you..."), 7 s later the game's own screen ("The Darkness Consumed You. Restarting From Last Checkpoint..."), then back above
the hall by the crystal; Crota, at half his health, and all his squads were gone, and the crystal brought them back whole.
Seen too in the Abyss, on the Bridge, in the hall behind it and with Ir Yut, each back at its own points.

**What the client does** (this executable; D1 Reimagined's tester and live captures agree):

- The membership's region table block has the host's side of a wipe at `+0x21C0` (`0x80800C93`: `{u8 number, i3 state,
  i32}`), the client's authoritative data the client's at `+0x200` (`0x80800C21`: `{i3 state, u8 number, i32 since}`).
  `003d5b10` runs each frame. Any host state but 0 and 4 starts it: the screen fades (the effect `hard_wipe`), 1, 2, 3, and
  at 4 it waits for the host's 4 and a lifetime of 3 or 4. Then the rules are read again, the player is made, and it is at 0.
- Nobody spawns while either side is not at 0 (`003d5f30`). After 120 s the client gives up and goes to orbit (`002a2990`).
- `hard_wipe_globals` (kind 34, A `0x808004A4`): `+0` a darkness zone; it holds only in the bubble that the lifetime names at
  `+0xC` (`003d5f90`). The countdown is a timer from `+4` on: running, least, most, base, length, start, rate; what is left is
  `length - ceil((now - start) * rate)` in host ticks (`0012d360`).
- That one may not respawn there is a **rule** (`7005ebae`, `00412800`). A game mode has 40 to 60 of them (63 modes, tag
  `80b1a070`): the raids' has this one on, others do not. The lifetime can change rules (`+0x10`, a list of `{name hash,
  typed value}`), and the client reads them all again when that list changes (`0011de50`). The host turns it on with the zone,
  or a player in a story mission would be back before the wipe.
- Where a player comes back: the spawn points with the name at the lifetime's `+0x4CC`, if he is in the slice set at `+0x4C8`
  (`0010cb60`); else the ones his last way into the set named (`+0x580`). The list of named points is at `*025d7678`.

**What the host does** (`wipe.rs`, one per instance; `ah.rs`, `wipe_tick`): the last death, 0.6 s, the countdown (7 s, the
live host's), state 1; when every client is black the lifetime goes to 0 and the scripts begin the phase again; then lifetime
3 and state 4; when every client is back at 0, so is the host. If the phase is in another bubble the group is moved first.

**What begins again** (`script.rs`, `begin_again`): the phase, and every encounter whose own scripts were woken or changed
anything since the phase began, with their first values and their `@startup` scripts. Everything those changed since is taken
back: squads, members and objects go, sequences and trigger groups stop, triggers are armed anew. The root's scripts and the
encounters that were only called keep what they know: the scripts are written for that (`enc_raid_bridge.es` counts tries so).
The audit wipes the party out in every darkness zone, 4 s, 30 s and 120 s into it: 39 wipes in nine missions, and every
mission that got to its end without them does with them (`every_mission_goes_on_after_wipes`).

`set_respawn_point(slice set, name)` and `clear_respawn_point()` are done. The names in Crota's hall, found by hashing likely
ones: `lens_finale_spawn` (by the crystal), `lens_council_spawn1` (the hall's west end), `hall_spawn1` (behind the bridge);
a hash does as well (`"0x17c888d2"`, the foot of the Hellmouth). Without a name the game takes the points nearest to where one
died: in the Abyss that was the same place again;
eight sets have none yet.

Not done: a wipe in a Nightfall goes to orbit; the live host's incidents `hard_wipe` (3026) and `insertion_point` (3732), whose
bodies are not decoded. Not tried: more than one player, and a wipe that moves the group to another bubble.

### Waypoints and the progress counter

`backend/src/objectives.rs`. Seen in our game: the marker of "find the ship" on the radar (A Guardian Rises, 104). "Proven" here means read in this executable or in the packages.

**Objectives were never on the wire.** `sensor::a_tag` had no type for kind 32, so the host kept each objective's value, logged
it, and sent its row with "image absent": the client's default, an objective that is not shown. So neither the title nor a
marker could appear. The type (`0x80802A1B`) is in the row's definition (all 6,081 of them); `set_value` now refuses a kind
that has none, and `what_a_script_sets_is_in_the_frame` reads the values back out of a frame.

**The value**, copied whole to the client's objective at `+0x1B0` (`0040a8d0`):

| Field | Meaning | Read by |
|---|---|---|
| `+0x00` | mode: the HUD shows 1 and 3 | `0040ad60`, `0040ae20` |
| `+0x04` row | a trigger volume that says the player is where the marker leads; none: the bubble does | `003d87b0`, `001339d0` |
| `+0x0c` | which of the definition's texts | `0040ae20` |
| `+0x30`, `+0x34` | count, total | `0040ae20` |
| `+0x38` row | count from this row instead (a squad's living, an object's health). A row of all zeros is a row, not none, and hides the counter | `0040ae20`, `001076c0` |
| `+0x40`, 10 x 0x40 | waypoints: `+0x00` type (0 none), `+0x0c` **bubble**, `+0x10` position, `+0x20` target row | `0040a8d0`, `003d77a0` |

- **What shows a marker**: a waypoint with a type and a target (`003d77a0` puts it in the HUD's list, which holds eight; any
  other is taken out, so a waypoint of zeros, or a cleared objective, clears it). Type 1 is D1 Reimagined's, seen in their game.
- **Where it is**: the client finds the target (`003d89d0`): a squad's living members, one marker each, an object, a player
  (`0010a010`), or a nav point (kind 44) where its definition puts it (`00109880`). A nav point's row has no value and
  needs none: our traces found them bound. Only when it finds nothing does it take the waypoint's own position.
- **The bubble** is the target's: the marker compares it with the player's bubble (`00345620`), and the path to the target
  starts at the registry slot of that bubble's first slice set, `(bubble & 0x3f) * 8`, unchecked below 0x80
  (`0010d950`, `0012d6c0`, `00345860`). Each nav point's definition holds it: `tools/packages/nav_points.py` writes
  `nav_points.tsv` (2,199 rows, every kind-44 row of every bundle, none in two bubbles). In every world the bubble's slice
  set exists (12,383 pairs of world and nav point; in 121 more the nav point has no bubble, -1).
- D1 Reimagined sends the client's **machine id** there (14), and so did we. 14 is by chance the bubble of A Guardian Rises'
  first nav point. In the eight activities that crashed for them once an objective named a nav point (their #805: 184, 187,
  189, 193, 214, 218, 223, 235) there is no slice set 112 (14 x 8), which fits; that it is the cause is an **inference**.
- **The definition** also has the counter's style (text entry `+0x12`, 0 none) and the marker's (`+0x11`: 0 as its type says,
  1 along the path, 2 straight to the target, 3 none in its own bubble). `po_kill_reinforcements` and `po_repel_fallen01`,
  which the scripts count from 0 to 3, have style 1; A Guardian Rises' objectives have 0, so it never shows a counter.

**The scripts.** `nav_point_activate(nav)` names the nav point; `nav_point_activate_with_fallback(row, nav)` names the row (`_squad` and
`_object` of `act_moon_m5_strength` are kind-61 rows, which `003d87b0` looks up by their identifier) and gives the nav
point's bubble and position, which the client then falls back to (**inference**: the position is there for that, but no live value was
compared). `progress_activate(0, total)`, `progress_update(n)` and `progress_is_complete()` (n >= total) are the script's own numbers;
slot 0 is the only one a script names. A script that does not count sends `+0x38` as before (zeros), so that an objective whose
definition has a counter does not read 0/0. `clear()` drops the waypoint and the count.

### Sequences that stop or switch, and trigger groups

All read in the executable; none seen in our game.

- `sequence.stop()`: a new step at `+4` ends what plays, and 0xFF plays nothing (`0040ce50`). A stopped sequence `is_done`.
- `sequence.set_switch_mask(m)`: `+8` how many switches are set (up to 3), a mask for each from `+0x0c`; the **highest bit** set
  is the state the switch takes (`0040e050`, `0008fa00`), with no new start. It is music: Restoration's `seq_m_cue1` has one switch of four
  states, and its script goes 3, 7, 15. The host sets the first switch only; 12 of 5,933 sequences have more.
- `trigger_group.activate()` / `deactivate()`: {volume row, 1 or 0}; the client makes the volume's own effect or takes it away
  (`0012c920`, `0012f1f0`, `0012eed0`). The volume is the one the group is declared with (`bind`, the Vault of Glass). The
  packages name none, so a `tg_x` without one gets the `sv_x` beside it: an **inference** from the names, which holds for each of
  the six groups scripts use so.

### Named members and carriers

`backend/src/members.rs`. A dropship is a squad with one named member (`sq_dropship_west__pilot`), and that member is the ship.
Its row (kind 2, A `0x80800868`) can do what a squad's row cannot: carry orders and let other squads go. **Not yet run in the
game.** Unit-tested, with the row encoded and decoded by our copy of the client's layout.

**Proven from the binary** (01.33). Offsets are into A, B is the component from `+0x1AC`:

| Field | Meaning | Where |
|---|---|---|
| A `+0` | generation. A new one puts the body away by `+4` (0 deletes, 1 kills, else keeps it) and starts B from 0 | `001bea00` |
| A `+5` | how it comes: 0 and 2 make the body, 1, 3, 4 do not; 3 leaves it to a carrier | `001beb40`, `001bedf0` |
| A `+6` | it is to be there | `001beb40` |
| A `+0xB0`, `+0xB4`, `+0xB8`, `+0xC0` | command script: cookie, first order, how many (at most 32), 64 bytes each. A new cookie starts it | `001be5c0`, `001683d0` |
| A `+0x8C0`, `+0x8C4`, `+0x904` | squads to let go (at most 8) and the drop's number. A new number starts a drop | `001be780`, `001bde70` |
| B `+0xC`, `+0x10` | the order it is at (their count when all are done), the cookie | `00168a60` |
| B `+0x30`, `+0x34` | the drop it took, and whether it is still at it | `001bda50`, `001bf660` |
| B `+0x3C` | a fraction in 4 bits, 1 with no body and not dead, 0 once dead | `001bf2a0` |
| B `+0x44` | it died, was deleted by the game, or could not be made; not made again in this generation | `001bec40`, `001be140` |

An order is its number at `+0`, an end condition at `+4` (0: the order's own end) and a payload at `+0x10` (wire kind 38,
`0102a500`; factory `001684a0`; the payload types by the hashes in the client's handle table):

| Script | Order | Payload |
|---|---|---|
| `snap_to(path, i)` | 0 | path row, point |
| `scripted_sequence(name)` | 1 | name |
| `sleep(s)` | 2 | seconds |
| `move_to(path, i, stop)` | 3 | path row, point, stop. Without stop the way goes on to the next `move_to` that has it (`001688f0`) |
| `set_channel_scalar(name, v)` | 7 | channel, four floats |
| `face(path, i)` | 8 | path row, point |
| `ability(name, argument)`, `point_targeted_ability(name, argument, points, i)` | 9 | name, argument, a word, points row or none, slot, point |

A path is a kind-56 row (`cps_*`) or a kind-45 one (`ps_*`): `0010a690` looks up no other. The point is an index into the
definition's own list and is **not checked** by the client (`00167540`). All 22 paths that these scripts' dropships use (four
missions of the Moon and the one of Dome C) have the points named: The Dark Beyond's six have 3, 1, 1, 1, 2, 1.

- **One body, not two.** The spawner does not count a member that has a row (`00103f70` skips entries with an actor at `+0x50`),
  and its death is not in the squad's tally (`0017abb0`). So the squad's count for that cell is 0, and the squad's living are
  its own bodies less its dead **plus** its members' rows that stand.
- **A drop.** The squad goes out with `+0x75` = 3: the client makes nobody (`00102c10`). The ship's dropper (`0045ae20`, states
  1 to 4, `0045af90`) makes the bodies the squad lacks and ends the drop (`0045ad00` -> `001bf660`); the squad then gets 2, which
  makes whoever is still missing. A drop given to a body that is gone counts the squads dead (`00104070`), so the host does not:
  the squad is placed as before. A drop not finished in 45 s (our limit) lets its squads go too.
- **`remove` and `kill`.** A new generation of the squad with no bodies and `+0x74` 0 or 1 (`00103b80`: `0017a670` deletes,
  `0017a3f0` kills); its members with rows likewise by their own `+4`.

**Which members get a row.** Only those a script gives orders, lets drop, asks for health or script state, or places or puts away
by themselves (`script::own_members`, from the scripts' text). The others stay bodies of their squad, as seen working in the Breach.
Such a member is also placed when its squad is.

**Inferred, not proven.**

- That 2 is what the live host sent after a drop, that the numbers count from 1 for each placement, and the empty names at
  `+8` to `+0x20`: D1 Reimagined's reading of live rows. They also say that a dropship flew with these orders in the real client.
- `+0x3C` is health and not the shield: `+0x40` beside it is the fraction of another kind of damage section (`004f61b0`).
- A scalar goes into all four floats of its channel. The ability's word at `+8` is sent as 0; nothing seen reads it.
- That a ship's body is made although its squad has no spawn point; the first order puts it on its path.

**Unknown.** Temperaments and awareness (`+0x2C`), named passengers (`passenger.seat`), and the other names of
`e_command_script_state`: only `executing` is answered. A body without a dropper that is told to drop has its squads counted dead by the
client; no script here is known to do it.

**In the audit** the simulated client reports a member's body, its health, its orders done and its drop done, in the time the
other reports take. The player shoots every member but a carrier, and a ship whose orders end with the ability `dropship` goes. The
Dark Beyond, mission_traitor and raid_promise now end.

**Seen in the game** (The Dark Beyond, 174, from its start). The film played in its own slice set (9) and the group came back to 8;
"Track the Guardian" and "Hack colony equipment" showed with their waypoints; holding the button ("Deploy Ghost")
reported the use by the object's identifier (0F93E94C). 13 s later the west ship was made and flew in (`order` 0, 1, 2).
After the player left the drop's volume (29/55) it let squad 22 go (`drop_id` 1, `dropping`), the two Fallen stood, and the ship flew off
and was gone (`dead`), so its way out does end with its deletion. The drop itself took longer than our 45 s limit there, on a bench
that draws about one picture a second. Not seen: the later ships, and the mission's end.

**What that run needed.**

- **A grant for each world.** Back from the film the client was in a new world without authority: it takes a grant only when its
  number is new (`002a1ab0`), and makes no object without one (`00108360`). The host's was always number 1, so after any film in the
  middle of a mission no button, door or chest came into being. The number now goes up with each world.
- **A public instance keeps to its own bubble.** The client tells every host of all its slice sets. The public one answered with the
  mission's own rows, idle.

## Not yet done

- What is left of wipes: "Wipes and respawn points".
- The engine side: the native libraries the scripts import (`native.activitylib`, `native.bundlelib`,
  `native.spasahalib`) and the binding of `*_d_execute_impl` functions are in the executable; none of it is
  reconstructed.
- Retail 01.33: whether its packages carry the same scripts, compiled the same way, has not been checked here
  (the v44 research reported only fragments). Until it is, every alpha-to-retail difference is unknown, not
  absent. The alpha has no Cosmodrome scripts, so the prologue is not among them.
- No instruction has been executed; the listings are a disassembly, not a decompilation to Lua source.
