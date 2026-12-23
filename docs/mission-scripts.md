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
- **Alive and dead.** The sense's B value (`0x80800357`) has the generation at `+0x00`, the live count at `+0x0C`
  and the dead per cell at `+0x1C`. `alive_count` answers 0 only when the client runs the squad's own generation and
  counts everyone wanted among the dead. A live count of 0 alone means nothing: it is there before the spawn, and
  members can go away without dying (in the Breach three far squads went to 0 at once and came back 50 s later; the
  client makes again whoever is missing and not dead).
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
- **Open: squads that vanish.** Members far from the player go away together without being counted dead and are made
  again within a minute (`sq_m0_fallen_gating` three times in 12 minutes, the Breach's mine squads once or twice a
  run). Why is not known: the client's own doing, or a task whose place they cannot reach. The mission scripts are
  not misled by it.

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

## Not yet done

- The engine side: the native libraries the scripts import (`native.activitylib`, `native.bundlelib`,
  `native.spasahalib`) and the binding of `*_d_execute_impl` functions are in the executable; none of it is
  reconstructed.
- Retail 01.33: whether its packages carry the same scripts, compiled the same way, has not been checked here
  (the v44 research reported only fragments). Until it is, every alpha-to-retail difference is unknown, not
  absent. The alpha has no Cosmodrome scripts, so the prologue is not among them.
- No instruction has been executed; the listings are a disassembly, not a decompilation to Lua source.
