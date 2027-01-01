# Native keyboard and mouse

Goal: keyboard and mouse as a first-class PC input path, with no more latency than the best PC
shooters. The game must never see an emulated controller for keyboard and mouse. Highest priority
(owner, 2026-12-04).

## Where it stands

The console game only knows the PS4 pad: its imports are `scePad*` and `sceImeDialog*`. What d1-native
does today:

- **Game controller:** the engine's gamepad module reads the PC controller device (P0081); no `scePad*`
  import is called any more. See "Done: the controller on the PC controller device" below.

- **Mouse look:** through the engine's own look path (P0020), every frame (P0021).
  - Raw counts (WM_INPUT on Windows, SDL relative mode elsewhere, no OS acceleration) are turned into
    radians and given to player 0 as the per-frame look deltas by the enhanced `input_abstraction_update`;
    the enhanced `player_control_update_player` (`0091b500`, reconstructed) turns them into the look
    action like the stick's, without aim friction. See "Mouse look in the engine's own path" below.
  - Player control and the camera run once per frame, and frames are now paced apart from the tick (P0021,
    docs/frame-scheduler.md), so the view turns every frame from the latest counts. Not yet confirmed on a
    real GPU (software rendering runs below the tick rate).
- **Keys and mouse buttons:** wrong in principle.
  - Until P0019, bindings (`bind_*` in d1-native.cfg) became DualShock 4 buttons and stick
    directions in `scePadRead` (hle_input.cpp): an emulated controller. Now deleted: see "Done"
    below.
- **Menu cursor:** a mouse pointer (P0022): while a menu cursor is up, the cursor sits exactly where the mouse
  is in the window; left click selects, right click goes back. See "Menu cursor" below.
- **Prompts:** already right. Button glyphs become the bound key's name (string_part_decode, hooks.cpp).

## What the engine already has

Reversed earlier (findings-log 2026-10-13 and 2026-10-14):

- **Input layering:**
  - pad poll: `gamepad_poll_all` `0xAE1E0` → `gamepad_poll` `0xAE0C0` → `gamepad_state_update`
    `0xADC00`, with 0xC0-byte pad states
  - input abstraction: `input_abstraction_update` `0x926910`, per player 0x300 bytes at
    `0x273EFE0`, which builds 21 abstract buttons and the stick floats
  - player control: `player_control_update` `0x91EE90` / `0x91B500` builds the unit action:
    look, move, weapon
- **A developer keyboard and mouse block** that nothing on the PS4 fills:
  - keys at `0x1AD4878 + k*4`, in Bungie's own key enum
  - mouse at `0x1AD4860`
  - `input_abstraction_update` reads it while the pad is idle: WASD → move floats, mouse dx/dy →
    the per-frame "external" look mode (`+0x280 = 1`, deltas in `+0x2A8/+0x2B0`), plus fixed
    developer keys for the abstract buttons
  - This is Bungie's own PC-style path into the abstraction layer, below the pad.
- **Weapons:** `0xBD5AA0` current index; `0xBD5340` slot; `0xBD7310` next usable. Setting
  player-control `+0x64/+0x68` doesn't select a weapon, because `0x91EE90` resets it from the unit
  each update.

## Design

1. **Native input device layer.**
   - Raw input (WM_INPUT, `RIDEV_NOLEGACY`) for mouse and keyboard on a dedicated high-priority input
     thread with its own message window, not the SDL event loop.
     - Every packet is timestamped.
     - Mouse counts go into one accumulator.
     - Key state goes into a native key table.
   - Linux: the equivalent from SDL/X11 raw events. The Linux build is for testing.
   - No polling interval sits between the device and the game.
2. **Keys and buttons go to abstract actions, not to the pad.**
   - Reconstruct `input_abstraction_update` (`0x926910`) faithfully in `src/`. The enhanced override
     takes keyboard/mouse as its own device:
     - bindings map keys to the 21 abstract actions and to move axes
     - movement is digital WASD with no stick emulation
     - nothing passes through `scePadRead`
   - The controller stays a separate device. The last device used picks the prompts, as now.
   - `hle_input.cpp`'s key → DS4 mapping and `hooks_injected_buttons` are deleted.
3. **Weapons selected directly.** Weapon keys select through the unit's own weapon-change path, found
   from `0xBD5AA0`/`0xBD7310` callers, instead of timing Triangle taps and holds.
4. **Look applied per rendered frame (the latency fix).**
   - The camera for each frame is built from the aim with every mouse count received up to that
     frame's camera build, not from the last tick's aim.
   - The simulation gets the same accumulated angle at its tick, so shooting matches what is on
     screen.
   - This needs the frame scheduler work (plan piece 4): the view has to update every frame, not once
     per tick. Do it together with decoupling frame rate from the tick, with no interpolation delay on
     the camera.
   - Then: the latest input sampled as late as possible before the camera is built, and the frame
     presented without queueing extra frames (present mode, frames in flight).
5. **Menu cursor driven by the mouse.** Done (P0022): the cursor sits at the pointer, clicks select and go
   back ("Menu cursor" below).
6. **Settings:** sensitivity (Destiny 2 / MW2019 scale, already done), ADS sensitivity multiplier,
   aim toggle/hold (`aim = toggle`, done), invert, key bindings in d1-native.cfg.

## Acceptance

- No key or mouse button reaches the game through `scePadRead`; a log check proves it.
- Built, launched and played:
  - movement, every action, weapon switching, menus with the mouse cursor
  - the controller still works alongside
- Latency, measured: from a raw input packet's timestamp to the present of the first frame whose
  camera includes it. Target: under one frame at any frame rate, with no 30 Hz steps. The owner's
  Input Timing Lab can measure it end to end.
- Recorded in records/patches.tsv as each function moves to `enhanced/`.

## Done: native keyboard and mouse (P0019)

- `native/src/native_input.{h,cpp}`: the key table (SDL scancodes, positional), mouse buttons,
  wheel and 64-bit motion counters. A press counter per key, so a tap shorter than a frame still
  counts once.
  - On Windows a raw-input thread of its own (WM_INPUT on a message-only window,
    `RIDEV_INPUTSINK`, time-critical priority) produces the keyboard and mouse. The cursor is
    hidden and held at the window's centre; SDL's relative mode is not used, since it would
    register raw input for its own window. A refused registration stops the game with an error.
  - Elsewhere the window's event loop produces them (SDL relative mouse mode: the X server's raw
    motion).
- `frontend_sdl.cpp`: `bound_input` evaluates the bindings once per game input frame. They target
  abstract buttons, not pad bits: hold, the game's short press (reload), move axes, aim toggle, and
  weapon keys. The controller (`poll_input`, now the PC controller device, P0081) carries only a real
  controller.
- `enhanced/evil/shared/engine/source/engine/input/input_abstraction.cpp`: the enhanced
  `input_abstraction_update`. Every section is the faithful one except the keyboard and mouse
  section, where the bindings set player 0's 21 buttons (held time in ms, down frames, analog) and
  move axes. It runs whenever any bound input is in use, and otherwise as the original does (no pad,
  or an idle pad).
  - Weapon keys select directly (P0082, below).
  - Mouse look: the per-frame look deltas (P0020, below).
- Tests:
  - `tests/replay/verify_input_abstraction_enhanced.py`: with no input, memory identical to the
    original; with bound input, exactly the bound buttons and axes. An inverted axis fails it.
  - In-game (`D1_KEY_TEST=activity:in_world:W@20+40,...`, through the same native input):
    - W moves the player.
    - Space raises the height by about 1.4.
    - Shift+W moves several times faster.
    - With every key released the player stays still for the remaining four minutes.
- Not tested yet: the Windows raw-input thread on a real machine (it compiles; the Linux event loop
  was the producer in these runs), and menus with the keyboard.
- Next:
  - frames between ticks confirmed on a real GPU (P0021 paces frames apart from the tick)

## Done: the controller on the PC controller device (P0081)

The engine's gamepad module (`include/engine/input/gamepad.h`): open `000ada40`, close `000adbd0`, the
per-frame poll `000ae0c0` and state update `000adc00`, vibration `000ae260`, light bar `000ae390`, and the
boot-time button check `0008a040`. All seven decompiled faithfully (`src/.../engine/input/gamepad.cpp`,
`tests/replay/verify_gamepad.py`, mutation-checked); the PC versions are in `enhanced/`.

- `native/src/pc_controller.h`: the PC controller device in PC terms. Buttons are by position (South, East,
  West, North, shoulders, sticks, Start, Back, touch pad, d-pad). Sticks and triggers are floats. It also
  carries the gyro in rad/s and up to two touch pad fingers (an id per touch, position as a fraction). Slot 0
  is the player's and always present. With no game controller plugged in it reads as a controller at rest,
  so the engine's pad never disconnects under keyboard and mouse play. Rumble and light take 0..1.
- `native/src/native_controller.cpp`: slot 0's state is the window's controller (`read_controller` in
  `pc_frontend.h`; SDL's game-controller mapping, gyro and touch pad) plus the test scripts' presses
  (`D1_AUTOPRESS`, `D1_STATE_PRESS`; letters by position now: `x` South, `o` East, `t` North, `s` West, `p`
  touch pad, `m` Start, `f`/`a` the right/left trigger; `D1_PAD_FILE`: a controller another program holds, read
  from a file at every poll). Rumble and light go to the window loop, which
  applies them (rumble renewed every half second, lasting a second, so it stops if the game stops asking).
- The enhanced poll reads the slot and the enhanced state update writes the engine gamepad state from the
  PC state. The trigger thresholds, held counters and touch tracking are the engine's, as on the console.
  Gone: ScePadData, the controller information, pad handles, the touch pad's resolution, the vibration and
  light bar parameter bytes. The module still asks the user service for the player's user: the voice chat
  reads it from the module (`000ad9f0`), and the voice code crashes on a user of 0. A rumble strength outside 0..1
  saturates (B0229; the console's bytes wrapped).
- The boot check skips the temporary storage's test when South + d-pad up are held (the console's Cross +
  up, 0x4010).
- Retired: `scePadInit`, `Open`, `Read`, `Close`, `ReadState`, `GetControllerInformation`, `SetVibration`,
  `SetLightBar`; `hle_input.cpp` deleted. The app-content calls in the boot check still translate.
- Not tested yet: a physical controller (rumble, light, gyro and touch pad), which this machine doesn't have.
  The scripted presses go through the same device, and the Earth patrol drives the game with them.

## Done: player_control_update_player (0091b500)

Order agreed with the owner (2026-12-04): this function first, for mouse look in the engine's own look path,
together with the frame scheduler; direct weapon selection later.

9,488 bytes, about 2,000 lines of disassembly (pseudocode `analysis/ps4-0133/pseudocode/00910000.c` lines
7104-8401), 56 callees. Arguments: (float dt, float f2, int slot, uint player, abstraction state of the
player (`+0x2a0` look_per_frame, `+0x2a2` sticks, `+0x2ac` angles, `+0x2c0` axes), int* control record,
float* action). Sections:
1. **Stick look** (when `look_per_frame` is 0):
   - `00928520` reads the player's look settings into a local block; `00926320` converts the sticks to
     floats.
   - Look layouts 1 and 3 swap the sticks; layouts 2 and 3 apply an angular snap: near a cardinal
     direction (within 0.61 rad for one stick, 0.17 rad for the other; the table at `0166b6a0`) the
     stick is pulled onto the axis, and the angle is recomputed with `atan2f`.
   - For each stick, the response curve and dead zone come from `00920990` (a curve record: type 2 is
     linear, otherwise `00239650` maps the length through the curve and `_FSin` rebuilds the vector), and
     `000aa760` normalises.
   - The axes are written to the state's `+0x2c0`-`+0x2dc`, with the same negation settings as the
     abstraction.
2. **Camera kick**:
   - `00900ad0` (P0003's hook) gives the kick and a flag.
   - When the unit has a zoom level (`*control != -1`, `+0x4e != -1`) and `00743be0` says so, a
     weapon-sway term from the motion (`+0x2b4`, `+0x2b8`, x 16/9) is added, scaled by
     `00bd3a50`/`00bd3740` (the zoom slowdown).
3. **Recoil recovery**:
   - `00bd3540`, `00bc9890`, `00bc9960`, `000915e0`, `00091710`, `000915f0` pull the accumulated kick
     (`control[0x34]`, `[0x35]`) back over time; `00bc99e0`.
4. **Look rate**:
   - `00928590` turn speeds, then `0091da30`: the move turned into the unit's frame, and the turn speeds slowed by how fast
     the unit moves (a curve in its movement state's look tag; sprinting about 0.4) and by effects on it. Not for the
     mouse (P0233): it turns the same whatever the player does.
   - With look unlocked (`*0273eb28 + 0xc` bit 0 clear) and the game not paused (`00591b30`),
     `00928670` turns the axes into this frame's rates. In per-frame mode it takes the deltas as they
     are.
   - When not per-frame, an acceleration ramp per axis (state `+0x2e0`-`+0x2f4`, curve records from
     `00920990`, `0091acb0`, `0091abd0`) scales the rate over time.
5. **Rate limits and zoom**:
   - When stick look is off, a curve record (`00920990` with kind 1) clamps both rates to +-its limit.
   - With a zoom level (`control +0x4e`), the rates are scaled by `00bd3a50` / `00bd3740` (the zoom
     slowdown).
6. **Camera kick and movement**:
   - `00920b90` applies the kick unless a menu, vehicle or emote check says otherwise (`008e3ae0`,
     `008e3b10`, `00958d30`/`00959fc0`, `009299b0`, `003f6ff0`).
   - `00914460` gives the movement basis.
   - When `00bc99e0` reports a platform, the basis is rotated by the platform's orientation
     (`008e7990`, quaternion maths, the constants at `01ac62b0`/`01ac63c0`/`0166b5d0`).
   - `00901580` builds the move part of the action (`action + 0xc`, `+0x1c`).
7. **Aim friction** (aim assist slowdown):
   - `006167a0(unit)` decides whether the target-friction pair (`local_60`) applies, and it's stored at
     `control +0x140`.
   - While it does, and anything is moving, the look rates are blended toward the friction rates using
     the tuning block from `00526f80()` (`+0x1c0`, `+0x1c4`, `+0x1cc`, `+0x1d0`).
8. **The action**: `action[5] = yaw rate x dt`, `action[6] = pitch rate x dt`, `action[11]` = state
   `+0x2d4`. With look locked or the game paused, all three are 0.
9. **Moving platforms**: when the unit stands on a platform that rotates it (`00bcf9e0`, the tag lookups
   through `006ed8f0`/`006ed9f0`, `00bcead0`, platform flags `+0xba` bit 3), the platform's turn since the
   last update (`000a7520`, `000a7d00`, `000a8030`, `00090bc0`, `fmodf` wrapped to 2 pi) is added to
   action[5] and action[6], and the platform's transform is kept at `control +0xf8` (`+0x134` = its id).
10. **Recoil bookkeeping**: the action's pitch and the accumulated kick (`control[0x34]`, `[0x35]`) are
    combined and clamped. Then the state's axes 0 and 1 (`+0x2c0`/`+0x2c4`) take action[0] and
    action[1].

The control record is the slot's record, `*0273eb28 + 0x20 + slot x 0x1a0` (the disassembly addresses it from
`*0273eb28 + slot x 0x1a0`, so its offsets there are 0x20 larger: desired yaw/pitch `+0x38`/`+0x3c` there are
`control +0x18`/`+0x1c`).

Reconstruction: `src/evil/shared/engine/source/omaha/player_control/player_control_player.cpp`, the sections
shared with the enhanced override through `include/omaha/player_control/player_control_player.h`. `integrated`.
- `tests/replay/verify_player_control_player.py`: 3,000 cases (stick and per-frame look, all four players and
  player 4, locked look, zoom, platforms, kick and recoil, curve records, the ramp's cut-off) identical to the
  original in every call, argument, byte of probe memory, action and abstraction state. Mutations of the
  stick store order, the recoil growth, the ramp cut-off, the platform's 2 pi, the friction flag, action[11]
  and a friction limit each fail it.
- Quirks kept: B0006 (the snap swaps the sticks' x components), B0007 (in per-frame mode the sway reads an
  unwritten local; 0 here, and the test runs those cases without sway), B0008 (no abstraction player: the
  ramp factors are unset; 1 here, unreachable).
- Mistakes the test caught while reconstructing: the slot record's offsets (0x20 too large, as above), the
  ramp's cut-off (0.0001, not 0), and two-float returns (`0091acb0`, `0091abd0`) that come back in xmm0.

### Mouse look in the engine's own path (P0020)

The engine has a per-frame look mode: with `look_per_frame` set (the keyboard section sets it), sections 1
and 4's stick curves, snap and acceleration ramp are skipped, and `00928670` adds the axes 2 and 4 divided by
dt to the rates, which section 8 multiplies by dt back into the look action. Bungie's keyboard section fed its
mouse there (counts x -pi/1000 / turn speed). Now:
- The enhanced `input_abstraction_update` takes the mouse look each frame (`render::mouse_look`, hooks.cpp:
  counts x sensitivity x 0.0066 degrees, Destiny 2's scale; mouse_invert) and writes axes 2 and 4 as those
  radians divided by the player's turn speeds (`00928590`). Mouse motion makes the bindings drive player 0
  like any bound input.
- The enhanced `player_control_update_player` is the faithful one with two changes when look is per-frame
  (keyboard and mouse): no aim friction (decided by the owner, 2026-12-04: as on Destiny 2 PC, the mouse is
  counts x sensitivity; the controller keeps the console's friction), and the zoom slowdown raised to
  `mouse_zoom_scale` (1, the default, is the game's own slowdown). The zoom slowdown, camera kick, moving
  platforms and recoil bookkeeping apply to the mouse in the engine's order, as they do to the stick.
- P0004's hook (counts added after player control) is deleted; hooks.cpp still wraps `0091b500` for the
  weapon keys and traces (`hook_function` wraps an installed reconstruction's jump).
- Tests: `verify_input_abstraction_enhanced.py` (the deltas are the radians over the turn speeds; a swapped
  speed fails it) and `verify_player_control_player_enhanced.py` (stick look identical to the original;
  per-frame look identical to the original with its friction neutralised, and the zoom exponent's scale;
  re-enabling friction for per-frame look, removing it for the stick, or a wrong exponent each fail it).
- In-game (Linux, lavapipe, Earth patrol via `D1_LAUNCH_ACTIVITY=93`, `D1_MOUSE_TEST=40,-10`, `D1_TIMING_TRACE`):
  every one of 212 updates turned the desired facing by 0.00691 rad yaw and 0.00173 rad pitch, which is 40 and
  10 counts at sensitivity 1.5 (0.0066 degrees per count), however long the frame took (0.2-1.7 s with software
  rendering). Not tested yet: a real mouse on Windows, zoomed aim with a real weapon, a controller and mouse
  together.
- Known, unrelated: some runs stall at `bootflow:intro_screen_display` (seen in runs before this change too);
  a rerun gets past it. Not investigated yet.
- Next: confirm frames between ticks on a real GPU; present without extra queued frames.

## Done: direct weapon selection (control_program_run, 00744990, P0082)

The weapon keys used to press the swap button (abstract button 13) through a hook, timed until the unit reported
the weapon. That is deleted. The engine's own place for the wanted weapon:

- `0091ee90` is not it. Its weapon choice, look and event building sit behind `000014d0`, which always
  returns 0 in this build. On the live path it calls `00744990` and copies the event that gives into the player
  control record, so a write to the record's `+0x68` is overwritten every frame.
- `00744990` (`include/omaha/player_control/control_program.h`) runs the player's control program: controls are
  data in this game. A program (a tag, one per player slot at `026c6ee0`) reads the frame's input (move, look,
  facing, the 21 abstract buttons) and writes the control event for the simulation. The slot keeps the wanted
  weapon index (`+0x78`); the program's swap button moves it, and the event carries it (`+0x80`).
- Decompiled faithfully (`src/.../omaha/player_control/control_program.cpp`), with a replay test over every callee
  (`tests/replay/verify_control_program.py`).
- The enhanced override sets that index from the weapon keys after the program ran. `weapon_1`..`weapon_3` ask
  for a slot the unit has a weapon in. `next_weapon` and `prev_weapon` step with the engine's own search
  (`00bd7310`) in either direction, once per press or wheel notch (previous used to be the same as next). A key
  pressed in a menu or while something holds the input is dropped.
- Between ticks nothing is lost: the simulation merges the events of the frames since the last tick
  (`00ba8660` -> `009146a0`: buttons OR'd, the newest aim and wanted weapon).
- Test runs: `D1_WEAPON_TEST=1@30,p@90` (index, `n` or `p`, at seconds), `D1_TRACE_WEAPON=1`.

## Done: raw input at any polling rate

The Windows raw-input thread reads with `GetRawInputBuffer`: everything queued in one call, instead of a window
message and two system calls per report (an 8 kHz mouse sends 8000 a second). It also takes devices that report
positions (remote desktops, virtual machines, tablets), adds a high-resolution wheel's partial steps up to whole
notches, and counts slow motion as mouse use (the prompts stayed on the controller's glyphs while an 8 kHz mouse
moved a count or two per report). A key let go and pressed again within a frame counts as a press.
- `native/tests/native_input_test.cpp` (ctest `native-input`): two million one-count reports against a frame loop
  reading as fast as it can, exact; taps, focus, wheels, positions.
- Under Wine (Xvfb, XTest motion) the thread's counts, keys, buttons and wheel matched a plain `WM_INPUT` reader's
  run beside it. Wine merges motion to about 540 reports a second, so 8 kHz delivery is not tested yet: it needs
  a real Windows PC. `D1_INPUT_STATS=1` logs the reports a second, the longest gap and how old the newest report
  was when a frame read it.

## Done: late mouse look (view_facing, 00920240, P0083)

Input is read at the start of a frame, and the world's ticks run between that and the camera. The camera takes its
direction from `00920240` (three cameras call it), which reads the facing the frame's control left. The enhanced
one adds the look of the motion that has come in since, scaled as the frame's look was (sensitivity, zoom), without
taking it from the counters: the next frame's input counts the same motion into the facing, so the view and the
aim stay one. An axis is left as it is when the frame's look didn't come out as asked (a limit, a platform, a
scripted turn), and nothing is added in menus, cinematics or with the controller.
`tests/replay/verify_view_facing.py` checks both. The GPU can take what comes in after that, too: [late-latch.md](late-latch.md) (P0147).

In-game check (Linux, X11 window, real X events, 12,000 counts at sensitivity 2, `D1_TIMING_TRACE=1`): each frame's facing
turned by exactly the counts that frame took (726 -> 726.01, 1366 -> 1365.98, ...), with later motion in the view.
In the same run the 3 and 1 keys and the wheel switched to the heavy weapon and back. That took one fix:
`mouse_look` dropped the motion of any frame more than a second after the last (meant for loading screens), so a
long hitch lost it; now only a gap much longer than the frames before it counts as one.

## The view against the mouse, frame by frame (P0237, P0238)

Measured in Earth patrol (Linux, software rendering, 50 frames and 120 ticks a second) with a 1000 Hz test mouse: each frame's view
(the facing and what the camera adds) against the mouse's count at that moment times the sensitivity. Standing, walking, sprinting,
jumping, sliding, crouching and aiming, it is off by less than 0.01 degrees a frame. What was wrong before:
- Frames the world's clock gave no time lost their motion, and the view went back by what the camera had shown of it (B0406). The
  motion is the next frame's now, and the clock slows down where it stopped.
- Player control got less than half of the time at this rate (B0405): the camera's kick, its recovery and the view's fades.
- Aiming changes the scale at once (by half for the weapon tried); motion shown before keeps the old one.

`00920b90` also limits how fast the turn may change (the unit's look tag, +0xe0 to +0xe8). These are 0, no limit, in every state
above; other states (the Sparrow, turrets, the super) were not looked at.

## Keys against the game, measured (P0239)

Earth patrol (Linux, software rendering, 22 to 33 frames a second), keys pressed by a script:

| | Before | Now |
|---|---:|---:|
| W, units a second | 6.4 | 6.5 |
| W and A | 8.4 | 5.4 to 5.9 |
| W, A and sprint | not measured | 9.3 (W and sprint 9.4) |
| presses the game saw of 200, one every 45 ms | 41 | 122 and 137 (a press and a release take a frame each) |

How fast the unit starts and stops is the same at 30 and 120 ticks a second, within what frames this uneven can show. A tap
(`Kind::tap`: reload, the map, the character screen) is a press of one frame, whatever the key does: the game acts when its button
comes up, so a reload used to begin with the key's release, 120 ms after the press at most. Seen in the game: a reload with R held
for two seconds (the button was down for 38 ms), and the Ghost with the map's key.

P0239 alone still tied a press to the frame: player control saw one state of the keys a frame, and the last row's third was lost.

## Controls by the world's time, not the frame's (P0240)

The world runs 120 ticks a second at any frame rate, and player control runs once for each, in the pass of the frame that has the
tick (the engine ran it in a frame's first pass only):
- `native_input.cpp` keeps every key change and every mouse report with the time it came. A tick's pass reads what came in its own
  piece of the frame's time (`read_until`), so two presses inside one frame are two presses to the game, in their order, and the
  aim of a shot is the aim at the moment of the click.
- `HeldButton::step` gives a button one state a tick. A press that came and went inside a tick is down for one; a key let go for
  less than a tick is up for one, then down (up to eight owed). In frames without a tick (more than 120 a second) the state stays
  what the tick before had, since the engine joins them (`009146a0`).
- `engine/input/control_steps.h` puts a pass's input in player 0's abstraction while player control runs, and the frame's back
  after it. Menus, prompts and push to talk read the frame's (`bound_input`), which loses no press either.
- A controller's state is read once a frame, and every tick of the frame gets that.

Measured in Earth patrol (Linux, software rendering, 25 frames a second): 200 of 200 presses seen by the game, one every 45 ms and
half of them 30 ms apart (41 before P0239); 119 control steps a second; player control got 9.91 of 9.99 s. The unit test has every
press arrive at 2.5 to 500 frames a second. The view against a 1000 Hz mouse is off by at most 0.011 degrees a frame, except in the
frames aiming starts or ends (0.06 to 0.29 in that one frame: part of its motion is at the old scale, part at the new). Not run on
Windows or with a keyboard in hand.

## Button pictures (P0241)

Prompts in text have their glyphs replaced by key names (`string_part_decode`). Some prompts are textures, in package 0151: Square
and Triangle (three layers each: pressed, outline, colour), the D-pad (four) and the two sticks. `button_pictures.cpp` draws a key
for each, with the bound key's name in the system's font, and hands it to the texture loader in place of the package's bytes while
the keyboard and mouse are in use. When the player takes the other device, the loaded ones are filled again. Seen in the game: the
Ghost's screen (E, ~, arrow keys). Not seen: the sticks' pictures, and the change to a controller in the game (unit test only).

## Sensitivity

d1-native.cfg, read again when the window gets the focus back:
- `sensitivity` (0.001-100, the Destiny 2 / Modern Warfare 2019 scale: 0.0066 degrees a count at 1);
- `mouse_vertical`, `ads_sensitivity` (multiplier while aiming), `mouse_zoom_scale` (the game's own zoom slowdown to
  this power: 1 as it is, 0 none), `mouse_invert`;
- `mouse_dpi` logs the centimetres for a full turn; with it `cm_per_360` sets the sensitivity exactly.

## Decompiled first

Each function this touches is reconstructed faithfully in `src/` with a replay test, then overridden in
`enhanced/` (docs/verification.md). Done:
- the keyboard and mouse device readers (`000ad300`, `000ad3a0`, `000ad670`, `000ad6a0`, `000ad6c0`): `integrated`
  (`src/evil/shared/engine/source/engine/input/input_keyboard_mouse.cpp`, `tests/replay/verify_input_keyboard_mouse.py`)

- the input system's per-frame update and reset (`000acf80`, `000ad160`): `integrated`
  (`src/evil/shared/engine/source/engine/input/input_system.cpp`, `tests/replay/verify_input_system.py`). The
  update times the frame and polls the pads, and never touches the keyboard and mouse state. Its enhanced
  override is where the native keyboard and mouse are sampled into the engine's own device.

- `input_abstraction_update` (`00926910`): `integrated` (`src/evil/shared/engine/source/engine/input/input_abstraction.cpp`,
  sections as helpers in `include/engine/input/input_abstraction_update.h`; `tests/replay/verify_input_abstraction.py`,
  4,000 cases with every callee recorded; mutations in the swipe, square-to-circle, radial, touch-region and
  keyboard sections each fail it). B0004 (mouse-button analog quirk) and B0005 (unchecked binding id) filed.

Earlier notes on it, as mapped before the reconstruction:
- `input_abstraction_update` (`00926910`): 7,155 bytes, about 1,600 lines of disassembly. Map of the function
  (from the pseudocode, `analysis/ps4-0133/pseudocode/00920000.c` lines 3304-4200), for the reconstruction:
  - **Entry.**
    - If `00001f70()` is true, `00926600(p)` clears players 0-3.
    - `000ad120` takes the input owner word.
    - At the end, `000ad140` releases it.
  - **Per player p (0-3).** Settings are at `0273ed48 + p*0xa8`; the abstraction state is at
    `0273efe0 + p*0x300`, 21 abstract buttons of 0x14 bytes each:
    - `+0` u16 held time
    - `+2` u8 down frames
    - `+3` u8 down frames before
    - `+4` flags (bit 0 cleared on release)
    - `+8` float analog
  - **Settings copy.** The player's first 0x90 bytes of settings are copied to state `+0x1a4`. Settings `+0x90`
    (s16) is the stick layout (0-3: which stick moves and which looks, with sign flips); `+0x93`, `+0x94` and
    `+0x95` are invert flags.
  - **When the pad is connected** (`000ad490(p)` is non-null):
    - Stick processing for each stick (pad `+0x44`/`+0x48`, s16 x/y), giving the stick at state `+0x282`/`+0x286`
      and its angle (atan2f) at `+0x28c`/`+0x290`:
      - when `0273fbe9` is set, optional per-player scaling from `005287f0(p)` (mode 2: square to circle)
      - a radial dead zone from table `0166b8dc` or the settings
      - re-scaling (`000ab190` is the vector length; sin and cos via `_FSin`), stored through `0092e580`
    - Touch and motion copies from the pad (`+0x50`-`+0xa2`, smoothed by `000915e0` with 0.6).
    - Buttons 0-16 from the pad (held time from pad `+0x1a`, down from `+4`, analog from the triggers `+0/+1`),
      or through the player's remap table (`005288b0`, `00528780`, `00528a00`).
    - Chords and dual bindings through `019b3300`/`019b3308` (0.4 analog thresholds), and buttons 17-20 are
      cleared unless a chord set them.
    - `00926320(p, sticks, out)` makes the move and look floats (`+0x2a0`-`+0x2bc`), placed by stick layout
      and invert flags.
  - **The keyboard and mouse branch** (player 0 only, when the pad and every abstract button are idle:
    `0005ce00` is all-zero over the sticks and the buttons):
    - `+0x280 = 1` (the per-frame look mode)
    - mouse dx/dy times -pi/1000, divided by the turn speeds 2.0944 and 1.0472, into `+0x2a8`/`+0x2b0`
    - arrow keys to look when no modifier is held, WASD-style keys to move
    - Bungie's fixed developer keys and mouse buttons into all 21 buttons (analog 1.0 when down)
  - **Otherwise**, when the player had input last frame (`0273fbe4 + p`), every button, both sticks and the
    floats are cleared.
- Then the enhanced override:
  - the faithful function, with the fixed developer keys replaced by d1-native.cfg's bindings
  - keyboard and mouse handled as a device of their own, not only while the pad is idle
  - the enhanced `input_update` sampling the raw-input thread's keys and mouse into the engine's device
- then the enhanced overrides

## Order

1. Native input thread and key table (raw input), with keys moved to abstract actions through the
   reconstructed `input_abstraction_update`. The emulated pad is deleted for keyboard and mouse.
2. Direct weapon selection (done, P0082).
3. Menu cursor (done, P0022).
4. Per-frame camera from the latest input, with the frame scheduler (plan piece 4).

## The screen bounds page (P0250)

SET SCREEN BOUNDS (the first start's setup, and in the settings) is a widget of its own. Its handler (`00ab0680`) changes the bounds by
the left stick's UI events alone (type 0xf, ids 0x1f and 0x20, which `ui_input_translate` makes of the abstraction's sticks), by the
widget's speed for each event; the confirming button stores them. The bindings drive player 0 without writing the sticks (P0019), and
the arrow keys are the d-pad's buttons, which the page doesn't ask for: so no key did anything there (B0391). The enhanced update of the
widget (`00ab05c0`, once a frame) asks the frontend which way the move keys and the arrow keys point (`render::direction_keys`) and
changes the bounds itself: no stick is made up.

## Menu cursor (P0022)

How the console's cursor works (found with hardware watchpoints on player 0's stick fields and on a stick
event, in orbit):
- `ui_input_translate` (`0094e520`, once per frame) turns the abstraction's sticks into UI analog events
  (type 0xf, ids 0x1f/0x20 left stick x/y).
- The cursor's stick handler (`00a7de40`) turns each event into a speed through the cursor's curve and adds it
  to the cursor's velocity.
- Each frame the screen's cursor update (`00985cd0`) runs the cursor update (`00a7e060`, reconstructed): the
  velocity slowed by curves, the moving state, the position (screen pixels) moved and kept in the area. The
  cursor object is at screen +0x310; hover and selection read its position and state.
- Bungie's own mouse path: `00985cd0` adds the engine's mouse deltas (`000ad670`, InputGlobals) and the arrow
  keys straight to the cursor position. Nothing produces those on the console (or here).

Since P0019 the bindings drive player 0 and don't write the sticks, so nothing moved the cursor. The enhanced
cursor update places the cursor at the pointer instead:
- The frontend (`render::menu_pointer`) enters pointer mode while the game keeps asking (the menu is up: at
  least 250 ms or three of its frames): on Windows the hold-at-centre rectangle is lifted (the window grab
  stays), elsewhere relative mode is left; the OS pointer stays hidden and starts where the game's cursor is.
  Mouse motion taken in pointer mode never reaches look (it is discarded on both switches).
- Whenever the pointer moved, the cursor's position is the pointer's window fraction x the screen size, kept
  in the area; the moving state advances as for a move and the velocity is left at 0 (a kept velocity made the
  stick's integration carry the move on). With the mouse still, the original update runs, so the stick works.
- In pointer mode the mouse buttons select (left: Cross) and go back (right: Circle) instead of their game
  bindings.
- Checked (Linux, Xvfb): in orbit the cursor sat exactly at the pointer at four positions, and the Director
  opened with the pointer on SET DESTINATION. Not tested yet: a real mouse on Windows, the character and
  inventory screens, menus opened in the world.
