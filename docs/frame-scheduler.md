# Frame scheduler (native port, piece 4)

Destiny's simulation runs on a fixed tick: 30 per second on the console. The PC port follows the model of
modern Call of Duty (owner's decision, 2026-12-04): frames are paced apart from the tick, your look and the
camera follow the latest input every rendered frame with no interpolation, and the world advances on its own
fixed tick. Next steps: the world drawn between its last two ticks, then the local player's movement every
frame (prediction), shots checked against what was on screen, and a higher world tick once its 30 Hz
assumptions are fixed.

The engine already keeps frame and tick apart (below); only the console's main loop tied them, by starting
the next frame one tick period after the last.

## How a frame runs

- The main loop (`00594460`, reconstructed) starts a frame when it is due and the render and GPU stage
  graphs are free: `00593970` publishes the frame's time (`00591d40`) and kicks three stage graphs (game,
  render, GPU).
- `00591710` (`game_time_advance`, reconstructed) turns the frame's real elapsed time into ticks and carries the rest of
  a tick over to the next frame. It gives two results: what the elapsed time amounts to, and what the frame runs. The
  shipped data (`018dcaa4` = 1, nothing writes it) makes the second one whole tick for every frame, whatever its length.
  See "Ticks and frames apart" below.
- A frame that owes several ticks runs the game's stages once for each ("passes"; `00591d40` publishes each pass's time,
  0x38 bytes at `026c6fd8`). Input runs in the first, player control too in the original (in every one since P0240), the camera and
  drawing in the last.
- The game stage (`0074bb00`) runs input and player control (look, `0091ee90` -> `00744990` -> `0091b500`) once per frame,
  with the frame's time when no tick is due, then the due ticks. (Since P0240 once per tick.)
- The camera is a stage of its own (`0074d110` -> `004cca40` -> the director `008ed0f0` -> the camera's
  update, `c_first_person_camera` `008e6980`), once per frame. It builds the view from player control's facing
  (`00920240`), not from the tick.

## How the console schedules a tick

| | |
|---|---|
| `00593f00` | builds the "time control config globals" (pointer at `026bcd08`): `+0x08` frame period in microseconds (33,366), `+0x38` integer tick rate (30) |
| `00593880` | returns `+0x38` |
| `009067f0` | builds the game options; their first field is the tick rate, from `00593880` |
| `009067e0` | returns a pointer to the options in the game globals (`0273dcd0 + 8`), so to that field; 3 of its 23 call sites read the rate, the others read other options |
| `005915c0` | sets the game-time globals (`026bc880`: `+4` ticks per second, `+8` seconds per tick) from it |
| `00591710` | per frame: turns the real elapsed time into ticks of `+0x08` each (at most about two per frame), and recomputes the game-time globals from the same integer when a time-scale effect (slow motion) runs |
| `00594460` | main loop; waits until the last frame + `+0x08` (`00594a3b`) |

## What the port does

- `time_init_hook` (`native/src/hooks.cpp`) sets the time control's period and rate once, after `00593f00`
  builds them, from the `tick_rate` setting (default 120; the console's is 30). Everything that derives from them
  (the tick, the nominal tick, the game-time globals) agrees and nothing changes per frame. (A per-frame tick
  rate was the cause of the shaking in orbit and the world; it is gone.)
- The enhanced main loop (P0021, `enhanced/.../engine/frame/main_loop.cpp`) paces frames by the `fps`
  setting (0, the default: as fast as the renderer and display allow; else 1 / fps) instead of the tick
  period. It is the faithful loop with that one value replaced; `tests/replay/verify_main_loop.py` checks the
  loop against the original and `verify_main_loop_enhanced.py` the pacing.
- Checked (Linux, lavapipe, Earth patrol): the game reaches the world with `fps` unlimited and a 30 Hz tick;
  scripted mouse look turned the facing by its exact amount at every player control update. Software
  rendering runs at about 2.6 frames a second, below the tick; frames without a tick are tested with
  `D1_FRAME_STEP_US`, below.

## When a frame starts (P0087)

A vendor's low latency mode, when chosen, waits in addition to this ([low-latency.md](low-latency.md)).


A frame's input is as old as the frame's way is long. The engine starts frames as early as it can and has up to five on
their way (its game, render and submission stages each hold one, the GPU one, and one ready behind it). Wherever one
stage is slower than those before it, frames wait in line there. The pacer keeps that line empty. Its design is Forge's
(the user's own engine, `src/frame_pacer.rs`), whose CPU side is one thread; here it is three stages.

- **One CPU, one GPU.** With the GPU the slower: one frame being prepared, one being drawn. A frame starts so that it is
  ready right as the GPU gets free: when the frames ahead are predicted to be done, less the CPU's usual time.
- **No line, whatever was predicted.** None starts while a frame lies ready behind the GPU's. So one long frame holds
  back those after it instead of leaving a line that takes seconds to work off (up to four frames were seen in players' logs).
- **The CPU the slower:** its three stages go on overlapping, no frame waits, and nothing is held back. A hard limit of
  two frames was tried here in the model and cost 4 to 64% of the frame rate.
- **Predictions** follow a real change at once and leave a hitch out. They allow for how far the GPU's frames usually are off.
- **One for both renderers:** `native/src/frame_line.h` (every frame's way) and `frame_pace.h` (when the next starts), used
  by `frame_latency.cpp` (Vulkan) and `gfx/dx12/display.cpp`. The engine says when its stages are empty (`job_38`, the last
  of a frame), so that a frame that drew nothing holds nothing up. DX12 also waits for the display's own ready signal.
- The log says it every 15 seconds: `frame delay: ... ms on average from a frame's start (its input) to the GPU
  finishing it ... up to N frames at once`.

In the model of the test (`frame_pace_test.cpp`), a frame's delay without and with it:

| | without | with |
|---|---|---|
| GPU the slower (9 ms a frame) | 35.0 ms | 14.3 ms |
| the same, a 60 ms hitch every 200 frames | 39.0 ms | 14.8 ms |
| GPU and CPU alike | 34.0 ms | 23.3 ms |

At most two frames at once where the GPU is the slower, and no frame rate lost; with the CPU the slower nothing changes; with
the GPU's frames off by up to 30%, frames take 1.2% longer.

In the game (Earth patrol, a stand-in GPU that takes 140 ms a frame, two CPU cores): 147 ms between frames, 241 ms delay, two
frames at once. The timing before this: 207 ms between frames, 222 ms delay. It left
the GPU idle for 60 ms of each frame there.
Not measured on a GPU. Not covered on Vulkan: with `vsync = on` a frame also waits for the display, which this doesn't see.

## The world's time in a frame (P0231)

How far the world moves in a frame used to be the time between two frames' *starts*. Those are uneven even when the frames
are shown evenly (a start waits for whatever is behind), so the world moved by unequal steps between evenly shown pictures:
judder, worst while moving (B0394). `WorldClock` (`frame_pace.h`) gives each frame the world time at which it will be seen:
the last one's plus the usual time between finished frames, drawn 5% a frame towards the real clock, and set to it when they
are more than one and a half frames apart (a hitch, a loading screen). When it is ahead by that much it goes at half speed instead
of standing still (B0406). `main_loop` gets the difference to the clock from its
`starting` hook; without one it behaves as the original.

In a model of the test (17 ms frames with a player's log's variation) a step was off by 11 to 26% of a frame, 60% with the
rule in force that day under Reflex, and by 1 to 6% with the clock. In the game here, on two cores and no GPU, the steps came
out steadier (39 to 47 ms where they were 26 to 67) but the pictures' own times are too uneven to show a gain.

## Ticks and frames apart (P0130, P0139)

The console draws exactly 30 frames a second, so its data has every frame run one tick. Frames paced apart from the tick
(P0021) therefore ran the world too fast: at 120 frames a second four times. An earlier version of this document said
that frames without a tick were already happening above 30; they never were, and the software renderer used for
testing is too slow to have shown it.

- Measured with a test clock (`D1_FRAME_STEP_US=8333`: in the world each frame is that long to the engine, however long it
  took): 2 frames, 0.017 s, 2 world ticks. In the test of the function: 7204 ticks a minute instead of 1800.
- `00591710`, enhanced: the frame runs the ticks its elapsed time amounts to, none or several, and carries the rest on. The
  world keeps its speed at any frame rate. The engine's own limit, two in a frame when online, is not used: it would tie the
  world to the frame rate again below 15 frames a second (below 60 with 120 ticks). A frame longer than a tenth of a second
  counts as a tenth instead, or the seconds a load took would be run through afterwards (offline, 105 passes after 3.5 s).
- `00591d40` (`frame_time_publish`), enhanced (P0139): what several ticks in a frame broke. The engine makes a pass of the
  game's stages for each, which the shipped game never needed. Work done every other frame goes by a counter (`*026c70d8`,
  "simulation timeslicing"; `0074b2f0` odd, `0074b310` even) that every pass moved on, but the network's update
  (`00ae8060`) runs in the first pass only. With two passes in every frame it always saw the same half, the session never
  got the player's properties (`00b25870`), and levels never loaded. The counter counts frames now.
- `00594460`, enhanced: a frame's further passes start at once and don't count as frames. The GPU's pacing (P0087) made
  each wait a GPU frame, though they draw nothing.
- `0074ce50` (`tick_end_stage`), enhanced: the effects that advance with a tick (`007ce920`, `007d8c30`, `00873f50`,
  particles `008819c0`) are given a tick's length. They were given the frame's: the same while every frame is a tick
  long, a quarter of it at 120.
- `00929ef0` (`player_control_frame`), enhanced (P0138): player control runs every frame, but worked out its turning limits
  and fades with a tick's length (`00591b80`, in `0091ee90` and `00920b90`). While it runs, that length is the frame's.
- `0074bb00` (`tick_begin_stage`), enhanced (P0240): player control runs in every pass, each with its share of the frame's time, one
  tick, and the keys and mouse motion of that time (docs/native-input.md). The original runs it in the first pass alone, so what it
  did depended on the frame rate (P0237 had given that one pass the whole frame's time).
- `004cca40`, enhanced (P0135): the cameras and view blends moved on by a tick in every frame; now by the frame's length.
- `engine/frame/between_ticks.h` says how far behind the newest tick a frame is shown, for everything drawn between ticks.

### Once a frame or once a tick (P0226, P0227)

On the console a frame is a tick, so the engine never had to say which of the two it means. In a frame of several ticks,
work that answers something asked once a frame (the camera's and the menus' stage `0074d110`, in the last pass) must run
once too, and "a tick later" must not mean "a frame later". Every stage that reads the pass's flags was gone through for
this (`0074b210`, `0074bb00`, `0074be60`, `0074c210` to `0074ce50`, `0074d110`, `0074d2b0`, `0074d350`). Found:

| What | Before | Now |
|---|---|---|
| The 3D objects in menus: your Guardian and the class emblem at the character screen, the Guardian in the inventory. The menus ask for one each frame (`00980590` sets `027b9100+0x584`); `00accd40` answers in `0074ce50`, forgets the request, and takes out every object without one (events of kind 0x44). | Each further tick of the frame found no request. Gone with 2 or more ticks in every frame (30 frames a second at 120 ticks), there and gone where frames have 1 or 2 (B0372). | once a frame, in its last pass (P0227) |
| Render objects given up (`008044e0`) wait in a ring of three lists: `00803cc0` moves it on, `008046a0` frees one move later. The renderer still draws the frame before while the game works on the next. | Freed by the next tick of the same frame, under the renderer (B0373). | the ring moves on in a frame's last pass and is freed in its first (P0226) |

- Seen in the game at the character screen, 8 frames drawn at each rate, 120 ticks. Before: no Guardian in any of the 8 at
  30 frames a second, in 1 and 2 of 8 at 90 and 120. Now: in all 8 at 30, 45, 60, 90 and 120.
- To check any change to the stages: the character screen with `fps` = 30, 90 and 120. Software rendering alone always has
  12 ticks in a frame and never shows a difference between frames.

## The world between ticks (P0131, P0137)

The world still moves 30 times a second. What is drawn is its state one tick before the frame's time, between the last two
ticks, the same for the view and for every object, so they never shake against each other
(`engine/frame/between_ticks.h`), at any number of frames to a tick or ticks to a frame.
Nothing the simulation reads changes. The price is up to one tick (33 ms) of delay in what is seen to move; looking
around has none (P0020, P0083). A higher tick rate would shorten it.

**Objects** (P0137, `omaha/objects/object_draw.h`). When the simulation of a frame is done, jobs copy what drawing needs of
every visible object into the frame ("extract", the engine's word: `feature_renderer_extract_per_view` and others; 23
feature renderers, table at `026ec230`, extraction at `+0x20` of each one's functions).
- Rigid objects (`0106e110`, `01056960`): a matrix from `002dde50`, from the object's place (object table `02692228`,
  `+0xd0` rotation, `+0xe0` position and scale).
- Skinned ones (`008961e0`): root and bones through the animated component's functions (`00354ef0`, `00354d60`; in the game
  `0031e460` and `0031dad0` for every one looked at), into a record from `00893df0`. Bones are relative to the root.
- The overrides of these four put the place between the last two ticks there. The component's functions are also
  asked by the simulation (cloth, ragdolls): only what goes into the record is changed. The first-person weapon's root
  is set on the view every frame (`005b81f0`) and stays; its bones, so its animation, are done.
- Not between ticks: the first tick an object is seen, when it wasn't drawn for 12 ticks, and a jump of more than 8 units
  between two frames.

**Drawing eight bones at a time** (P0156, `00354d60`). Each render handle keeps two unblended sets of transforms,
with separate tick numbers for each bone. Eight consecutive bones can advance together even when their previous
ticks differ. AVX2 transposes an eight-bone block so each lane does one bone's distance test, quaternion sign
choice, normalization, position and scale. Cold ranges only need to save the new poses. Short tails and mixed
histories go one bone at a time. Simulation callers still get the unmodified pose.

`verify_object_draw.py` compares whole ranges against requests for one bone at a time on a second handle.
It checks 2,259,905 poses byte for byte, including tick wrap, repeated ticks, overlapping ranges, tiny rotations,
teleports, infinities and NaNs. Changing the SIMD normalization threshold from 1e-6 to zero fails on the second range.

`python3 tests/replay/bench_object_draw.py EBOOT fb576c2` compares the old enhanced code with P0156.
Linux, Clang 19.1.7, -O2, -ffp-contract=off, AMD EPYC 9V74 VM. Median of 61 paired samples of 1,024 synthetic
poses, alternating order. Each pose includes reading the component's data. Warm poses draw four times per tick.
New poses use a different object each time with record allocation outside the timer. Two runs gave the following
median ratios of old to new CPU time. These measure the bone copy and interpolation only. In-game frame time
and the frequency of each range size remain unmeasured.

| Bones per range | Warm | New object |
|---|---:|---:|
| 1 | 1.00–1.03× | |
| 7 | 0.98–1.06× | |
| 8 | 2.27–2.42× | |
| 15 | 1.54× | |
| 25 and 15 in separate calls | 2.08–2.12× | |
| 40 | 2.79–3.00× | 1.77× |
| 128 | 2.81–3.18× | 1.87–1.98× |
| 255 | 2.67–2.86× | |

**The view** (P0131, `omaha/camera/observer.h`). The director (`008ed0f0` -> `008e3e60`) has its camera fill a command every
frame, `observer_set_command` (`008ef110`) hands it to the observer, and `006ea050` -> `005b81f0` places the first-person
weapon on the result. In first person (`008e6980`, camera type 4) the position is the unit's eye, `00bd31e0`; 19
other functions call that one, aim among them, so it stays as it is and the command is moved instead. The follow
camera (type 0) is moved by as much as the eye is. A step longer than 30 units a second plus twice the unit's own
velocity is a teleport and is not slid over. Shots still come from the simulated eye.

Not between ticks yet: particles and other effects (they move with their own step at the tick), lights on objects,
cloth, the name plates, and the cameras of other types (`camera_type`).

Tests: `tests/replay/verify_object_draw.py`, `verify_observer.py`, from 5 ticks in a frame to 33 frames in a tick. In the game (Linux, software
rendering, Earth patrol, walking, with the test clock at 120 frames a second): a tick in every fourth frame; the view went on
by 0.049 units in every frame, where the eye goes 0.2 in every fourth; the player's own body and gear were drawn at the
view's place to the last digit logged, up to 0.12 units from where the simulation had them. At the other end, at 20 frames a
second (one tick and two in turn) the view went on by 0.293 units a frame, 0.005 more or less, the body by 0.194 in
every tick; at 13 frames a second, on the character screen, 300 ticks ran in 10.00 s. With `tick_rate = 120` a level loads and runs with
12 ticks in every frame, and walking has the same speed (5.85 units a second, 5.94 at 30). Player control's actions of
frames without a tick are kept for the next one, joined by the engine (`00ba8660`, `009146a0`). Not run on a real GPU, not on
Windows.

With P0140 the Earth patrol loads and runs at `tick_rate` 30, 60 and 120 (Linux, software rendering, 640x360): in the world
100, 106 and 105 s after the start, the first frames there within 7.3% and 7.0% of the pixels (more than 16 of 255 off) of the
build before it at 30 and 60. A fight at 120 in the Breach (activity 164, slice set 24): the Fallen come, shoot
and kill, shots land, the respawn counts from 4 to 1 in three seconds, and the Guardian comes back whole. What a tick costs the
processor was not measured on a PC. In the game at 120, 5,318 ticks had 1,327 steps of 1/30 s; a further tick of a frame
(a pass that neither reads input nor draws) took 4.0 ms on two processor cores that were also rendering. That is time
passed, not work: profiled over 105 frames of 12 ticks each (Earth patrol, standing still), the tick itself (`0074be60`)
used 2.3 ms of CPU a frame, 0.2 ms a tick, the other stages of a pass not counted. A fight has not been profiled.

The same input in the same frames (`D1_STATE_PRESS=clock:...`, 1/30 s a frame) at 30, 60 and 120 ticks:

| | 30 | 60 | 120 |
|---|---|---|---|
| walking, units a second | 5.8 to 5.9 | the same | not measured in this run |
| a jump with the button held: height, time in the air | 2.38, 1.23 s | 2.42, 1.23 s | 2.46, 1.23 s |
| a double jump | 4.43, 2.20 s | 4.48, 2.23 s | 4.50, 2.27 s |
| grenade, a class's melee, a shot, a reload: compared by eye at the same moments | | the same, up to a frame sooner | the same, up to a frame sooner |
| a Sparrow, moved sideways: how far, fastest | 2.32, 4.5 | 2.32, 4.2 | 2.32, 4.2 |

What is left of the difference in a jump's height is the smaller steps. A jump begins three ticks after the press, so sooner at a
higher rate; a button let go within 0.1 s is then still held for part of the jump, and it goes higher (0.1 s: 1.93 at 30, 2.20 at 60).

On getting on a Sparrow the view takes its direction, once, in the first frame drawn after (`009205f0`), and its direction
changes in its third tick. With three or more ticks in that frame (90 and 120 ticks at 30 frames a second) the view starts level instead of
along the slope; at 120 ticks and 120 frames it is the console's.

## Systems that assume 30 ticks a second

Code that scales by the tick length adapts by itself. What needs fixing is code that bakes 30 Hz in, and, now that
frames are paced apart from the tick, code that runs once a frame but goes on by a tick. Confirmed cases are fixed
in the decompiled function and recorded in `records/bugs.tsv` (kind `limit`).

How the list was made: every use of 1/30, 1/60, 30.0 and 60.0 (constants and immediates), every caller of
`009067e0`, and, over the whole disassembly, a data-flow pass that finds tick counts compared with or added to a
literal, values multiplied or moved by a constant from their own last value, seconds turned into ticks and stored in
8 or 16 bits, and counters set to a literal and counted down. Static only: nothing here has been run at 60 ticks.
The pass follows one function at a time, in address order, so it misses values handed between functions and
amounts per tick that are data in tags.

Classes: **a** right at any rate; **b** bakes in 30 ticks, or a tick per frame; **c** not about the simulation's time.

### How the engine measures time

Most of the simulation asks: `00591b80` (`0023fd10`, `006e7910`) seconds per tick, `00591bf0` ticks a second,
`00591c60` / `00591c80` / `00591c40` seconds to ticks (exact, nearest, whole seconds), `005916e0` ticks to seconds,
`005916f0` the tick. The simulation's updates are also handed `{ticks, seconds}`. Where Bungie met the problem they
solved it as the overrides here do: `00bda150` decays by `pow(k, seconds x 30)`, and `00135c70` turns a chance per
second into one per tick, `1 - pow(1 - p, seconds)`.

| Address | What | Class | At 60 |
|---|---|---|---|
| `009067e0` | returns the game options, whose first field is the tick rate. `005915c0` and `00591710` (two sites) read the rate; the other 20 call sites (`003da250`, `00417810`, `00417b00`, `00536a10`, `005a2820`, `005a3bd0`, `005a4270`, `00755a00`, `008f9180` x4, `008f94d0`, `0092d310`, `00936960`, `00941310` for `00939060`, `00b1b0e0`, `00b2a170`, `00b9eba0`, `00ba06c0`) read other options | a; c | |
| `026bc880` `+4`, `+8` | read only by the functions of `00591510`..`00592220`, above | a | |
| `00213540` | Havok (2012.2) steps once a tick by the tick's length; no substeps. Its set-up (`00212c90`) states 1/30 s as the shortest step expected; no reader was found in the world's constructor | a | constraints and ragdolls get twice the solver passes a second: stiffer. Not measured |
| `0071a110` | projectiles move by the tick's length | a | flight steps half as long |
| `006fe1c0`, `006ffd70`, `006fffd0` | spin-up, heat, spread and recoil recovery go by seconds | a | |
| `005dbdc0` | an interval rounded up to ticks, with the amount per interval raised to match | a | |
| `00543f20`, `00543f70`, `00939b00` | timers in milliseconds; 30 only while no game runs | a | |
| `008f8a10` | the saved film's director: 1/30 only while there is no rate | a | |
| `004b81a0`, `004b8400`, `004b8670` | a spring: 30 x seconds | a | |
| `001c57a0`, `001c57e0`, `003a3200`, `003a3220`, `003a4450`, `003a45f0`, `003ab920`, `00370d30`, `0037d250`, `00384640`, `00386350`, `003ad760`, `003b4770`, `00680c50` | animations are 30 key frames a second in the data | c | |
| `007f24d0`, `0084dc40`, `007f9590` | the cloth and an effect step 0.0333 s in every drawn frame | a | four times too fast at 120 frames a second | `B0277`, P0142 |
| `0082f460` | the shaders' time, by the current tick | c | they move 30 times a second | `B0278`, P0141 |
| `008c3c10`, `008c5700` | the longest step of that effect | c | |
| `00807750`, `00876080`, `00876130` | 1/30 and 1/60 as shader constants | c | what reads them was not followed up |
| `0082f610`, `007f3560`, `0089b1f0` | the renderer: frames counted at 30 a second. By drawn frame; not followed up | c | |
| `00af9890`, `00e5d140`, `0052f130`, `001ce6c0`, `007c9940`, `00c44680`, `00c9f4e0`, `0034e620` | packets measured in 1/30 s, video frames, loading ahead, a smallest opacity, a debug colour, library and configuration defaults | c | |
| the other uses of 30.0 and 60.0 | angles, distances, scales; judged from the instructions around each | c | |

### Fixed

| Address | What | Class | At 60 (or fast frames) before | Status |
|---|---|---|---|---|
| `00900ad0` | camera kick per tick | b | twice the recoil | `B0001`, P0003 |
| `006feef0` | the time between shots, rounded up to whole ticks | b | up to a third more shots | `B0266`, P0132 |
| `007007c0` | the recovery after a burst, cut off to whole ticks | b | up to 1/60 s longer | `B0267`, P0132 |
| `004cca40` | cameras and view blends: a tick's length every frame | b | by frame rate: 4.8 times too fast at 144 frames and 30 ticks | `B0270`, P0135 |
| `008e1330` | the dead player's camera: a tenth of the way every frame | b | the same | `B0268`, P0133 |
| `008f7730` | the respawning player's camera: 3.75% of the way and a tick's movement every frame | b | the same | `B0271`, P0136 |
| `00382d40` | the end of a melee attack: a fifth of its weight a tick | b | gone in 1/12 s, not 1/6 | `B0269`, P0134 |
| `00797f00`, `007962d0` | entering an activity: waits counted as 150 updates; the world controller runs in every pass (`0074bb00` -> `00b9f450` -> `00783990`) | b (frame) | 5 s becomes 1 s at 150 frames a second. Shorter loading, or leaving too early | `B0276`, P0140 |
| `009187e0`, `0091a620`, `00917670` | timers on the player (`+0x674`, `+0x2842`; what they hold back was not established): ticks in a byte, at most 127 (`+0x824`, 16 bits, is not converted: who sets it was not found) | b | cut off at 2.1 s instead of 4.2 | `B0275`, P0140 |
| `0037d250`, `00380390`, `005f56a0` | seconds to ticks in a byte, not limited | b | wraps from 4.3 s instead of 8.5 | `B0275`, P0140 |
| `0073f410` | something shown only within 120 ticks of a change of the player's state (`+0x604`) | b | 2 s instead of 4 | `B0275`, P0140 |
| `00708e90`, `00708ef0`, `00709310`, `00709a20` | a 30-tick window after a weapon part leaves state 2, and the ticks passed in it | b | half a second instead of one | `B0275`, P0140 |
| `0019e770` | a value falls by 5% an update, to 0.05 (probably AI) | b | in half the time | `B0275`, P0140 |
| `001b3860` | 240 ticks before a record is used again (what for was not established) | b | 4 s instead of 8 | `B0275`, P0140 |
| `00195bc0`, `003d6940` | records older than 300 ticks are dropped | b | 5 s instead of 10 | `B0275`, P0140 |
| `003c2dc0` | 150 ticks before going on to the next entry of a list of objects | b | 2.5 s instead of 5 | `B0275`, P0140 |
| `001b0b00`, `001b1b90`, `001b2190`, `0014af90`, `001f6fb0` | windows of 5, 10 and 32 ticks (probably AI) | b | half as long | `B0275`, P0140 |
| `003d7a80`, `003d7c50`, `003d8f20`, `00496540`, `00122750`, `0037b170` | updates counted down from 30, 10 and 5 (the last goes 1/count of the way back each time) | b | half as long | `B0275`, P0140 |
| `003acc80` | turning while walking: 80% of the last value, 20% of the new | b | follows twice as fast | `B0275`, P0140 |
| `00452090` | a position goes a constant part of its way | b | follows twice as fast | `B0275`, P0140 |
| `007376f0`, `0073d0e0`, `0072e340` | 2 ticks of waiting for an answer | b | half the time | `B0275`, P0140 |
| `00920b90` | aiming, called from player control every frame: turning limits of so much a second x the tick's length | b (frame) | limits too loose by frames / ticks; when they apply was not established | `B0273`, P0138 |
| `0091ee90` | player control: the look's strength fades in or out over seconds, a tick's length a frame | b (frame) | the fade is too short by frames / ticks | `B0273`, P0138 |

Who asks for a tick's length (`00591b80`) in frames without a tick was recorded in the Earth patrol, walking, shooting and
jumping, at 60 frames and 30 ticks a second: 41 places asked, 34 only when a tick ran. The others: player control (P0138), the
shaders' time (P0141), the cloth's bodies (P0142), and `0048d0c0`, `0052e9a0`, `0052d380`, `0033a6d0`, `0033a840`, which pass it
on with the current tick or use it once, so nothing runs fast; objects' own shader times (`0048d0c0`) still move by ticks.

P0140 is one table (`omaha/main/tick_constants.h`): for each constant where it is, the original's bytes, what it means and so
how it scales. A number of ticks N becomes N x rate / 30 (a limit that includes N: (N + 1) x rate / 30 - 1), what is left
after an update k becomes k^(30 / rate). An 8-bit number that no longer fits moves out with its instruction. Times kept in
a byte stay in 1/30 s: the calls that convert seconds are redirected, and what counts them down does so on the ticks that
begin another 1/30 s (`authored_steps`, set where the current tick moves on, `00591ba0`). The two waits of the world
controller go by the frame's time the same way, at any tick rate. Nothing else is touched at 30.

Weapons: at 30 ticks a weapon tuned to `r` shots a second fires `30 / ceil(30 / r)`. The original at both rates,
measured on its machine code (P0132 keeps the first column at any tick rate):

| Tuned, shots a second (a minute) | at 30 | at 60 |
|---|---|---|
| 4 (240) | 3.75 | 4 |
| 6.67 (400) | 6 | 6.7 |
| 8 (480) | 7.5 | 7.5 |
| 11 (660) | 10 | 10 |
| 12 (720) | 10 | 12 |
| 13 (780) | 10 | 12 |
| 20 (1200) | 15 | 20 |
| 2.5, 5, 7.5, 10, 15, 30 | exact | exact |

Which weapons have which rate is in their tags, which were not read. Above 30 shots a second the original fires
several shots a tick (`006fe1c0`); at 60 ticks a rate between 30 and 60 would come out as 30, with P0132 too.

### Open

| Address | What | Class | At 60 (or fast frames) | Status |
|---|---|---|---|---|
| `008ded40` | a camera cut lasts 5 frames | b (frame) | shorter; probably harmless | open |
| `006f8250`, `0070a7c0` | ticks left until a time, at most 255 | b | 4.3 s instead of 8.5 | `0070a7c0`: harmless, its one caller (`006fc940`) only asks whether any are left; `006f8250`: open, no caller found |
| `00120ff0`, `00121430` | an effect's distances, every 31 and 16 ticks | b | refreshed twice as often | harmless |
| `004d72f0`, `004d7b60` | a hovering vehicle's look-ahead: three rays, each a third of the look-ahead time past where the last one hit, one a tick; dropped after 14 ticks | b | none: the distance doesn't depend on the ticks, the samples are only fresher | the 14 ticks keep their time (P0140), and so do the 15 after which the rays' pool drops one nobody took (`0020cc20`) |
| `0020cc20` | the pool of ray queries: a finished one nobody took is dropped after more than 15 ticks, one more than the vehicles wait. With only the vehicles' time scaled (14 to 59 at 120) both let the same one go, the list of free results became a circle, and `0020de80` never came out of it | b | a hang wherever something hovers (`B0388`) | P0140 |
| `00221710`, `00339d20`, `00426450`, `00441780`, `005885d0`, `0068c400`, `006befb0`, `008df570`, `00917670` | work spread over every 3rd to 16th tick | b | twice as often: more processor time; `00917670` also sends a dead player's camera twice as often | open, no change in play expected |
| `005ed270`, `005ac850`, `005acac0`, `005acd00`, `00653140`, `0065ae40`, `006beba0`, `006bfad0`, `005d8e80`, `005d92e0` | go by the tick's length, and are reached only through tables of component events. `005ac850`, `006beba0` and `006bfad0` check the simulation's ownership bits (`0267fe58`), so probably once a tick; `005d8e80` and `005d92e0` are general interpolators that may also be driven by a frame | a if per tick | | `006beba0`, `006bfad0`: right, only in frames with a tick; the others weren't reached (below) |
| `00911c50` | uses the length of two ticks; reached from the tick (`00914a80`) | a | | |

Functions of the camera stage's list that do not use the tick's length: `008fe9b0`, `008ffd80`, `00908220`,
`00923e00`, `006ba8c0`, `006ea050`, `0094ce00`, `008dd4e0`. `006563d0` does once (`0062b330`, a prediction one tick
ahead, which adds nothing up).

## The frame cap and the GPU's pacing (B0398)

The loop wakes `kStartsEarly` (13 us) before a frame is due and starts it then. Whatever holds a frame back besides its due time has
to be asked within those 13 us as well. Until B0398 the pacing was asked only once the due time was past: with a cap (`fps`), most frames
started without it and lay behind the GPU. To check any change here, run with a cap and without one.

The pacing plans with the CPU time that 85 of 100 frames stay under, over the last 16, and with the last list: it has to be there before
the GPU runs out of what came before (after 0.7 of the GPU's time for a frame).

The log says every 15 seconds where frames were held up (`frame line:`): how long each lay ready behind the one before it, how long the GPU
had nothing to do, and how long after the first list the last one came. The game (Earth patrol, 2 slow cores, `fps` 120, a stand-in GPU that takes 75 ms):

| | before | after |
|---|---|---|
| a frame's start to the GPU finishing it | 184 ms | 137 ms |
| frames at once | 3 | 2 |
| time between starts, the slowest 5% | 120 ms | 93 ms |
| frames a second | 12.7 | 12.3 |
