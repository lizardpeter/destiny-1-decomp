# Native keyboard and mouse

Goal: keyboard and mouse as a first-class PC input path, with no more latency than the best PC
shooters. The game must never see an emulated controller for keyboard and mouse. Highest priority
(owner, 2026-12-04).

## Where it stands

The game only knows the PS4 pad: its imports are `scePad*` and `sceImeDialog*`. What d1-native does
today:

- **Mouse look:** close to the right shape, but it runs once per game tick.
  - Raw counts (SDL relative mode on WM_INPUT, no OS acceleration) are accumulated by the 1 ms window
    loop into `g_mouse_dx/dy` (frontend_sdl.cpp).
  - A hook on `player_control_update_player` (`0x91B500`, hooks.cpp) drains them and adds yaw/pitch
    to the unit action after the game's own math. The stick pipeline is skipped: no quantisation,
    response curve, acceleration, dead zone or aim assist.
  - The hook runs once per simulation tick (30 Hz). So the camera turns at most once per tick, and a
    count can wait up to a tick (33 ms) before it moves the view, however high the frame rate.
- **Keys and mouse buttons:** wrong in principle.
  - Bindings (`bind_*` in d1-native.cfg) become DualShock 4 buttons and stick directions in
    `scePadRead` (hle_input.cpp). WASD is a stick and weapon keys tap or hold Triangle
    (`hooks_injected_buttons`).
  - This is an emulated controller, which is exactly what must go.
- **Menu cursor:** the UI cursor (Director, character screen) moves with the left stick, so with WASD.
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
5. **Menu cursor driven by the mouse.** Find the UI cursor code (Director, character and inventory
   screens) and give it absolute mouse positions, with clicks as select.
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

## Decompiled first

Each function this touches is reconstructed faithfully in `src/` with a replay test, then overridden in
`enhanced/` (docs/verification.md). Done:
- the keyboard and mouse device readers (`000ad300`, `000ad3a0`, `000ad670`, `000ad6a0`, `000ad6c0`): `integrated`
  (`src/evil/shared/engine/source/engine/input/input_keyboard_mouse.cpp`, `tests/replay/verify_input_keyboard_mouse.py`)

- the input system's per-frame update and reset (`000acf80`, `000ad160`): `integrated`
  (`src/evil/shared/engine/source/engine/input/input_system.cpp`, `tests/replay/verify_input_system.py`). The
  update times the frame and polls the pads, and never touches the keyboard and mouse state. Its enhanced
  override is where the native keyboard and mouse are sampled into the engine's own device.

Next:
- `input_abstraction_update` (`00926910`)
- then the enhanced overrides

## Order

1. Native input thread and key table (raw input), with keys moved to abstract actions through the
   reconstructed `input_abstraction_update`. The emulated pad is deleted for keyboard and mouse.
2. Direct weapon selection.
3. Menu cursor.
4. Per-frame camera from the latest input, with the frame scheduler (plan piece 4).
