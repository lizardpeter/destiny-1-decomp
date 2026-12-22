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
- `00591710` turns the frame's real elapsed time into ticks of the time control's period, carrying the
  remainder: zero ticks in a frame is allowed. At most `00b9f400()` ticks per frame (one in the runs so far),
  so below the tick rate the game slows down rather than skipping time, as on the console.
- The game stage (`0074bb00`) runs input and player control (look, `0091ee90` -> `00744990` -> `0091b500`) once per frame,
  with the frame's time when no tick is due, then the due ticks.
- The camera is a stage of its own (`0074d110` -> `004cca40` -> the director `008ed0f0` -> the camera's
  update, `c_first_person_camera` `008e6980`), once per frame. It builds the view from player control's facing
  (`00920240`), not from the tick.

## How the console schedules a tick

| | |
|---|---|
| `00593f00` | builds the "time control config globals" (pointer at `026bcd08`): `+0x08` frame period in microseconds (33,366), `+0x38` integer tick rate (30) |
| `00593880` | returns `+0x38` |
| `009067f0` | builds the game options; their first field is the tick rate, from `00593880` |
| `009067e0` | returns a pointer to that field in the game globals (`0273dcd0 + 8`); 25 call sites read it |
| `005915c0` | sets the game-time globals (`026bc880`: `+4` ticks per second, `+8` seconds per tick) from it |
| `00591710` | per frame: turns the real elapsed time into ticks of `+0x08` each (at most about two per frame), and recomputes the game-time globals from the same integer when a time-scale effect (slow motion) runs |
| `00594460` | main loop; waits until the last frame + `+0x08` (`00594a3b`) |

## What the port does

- `time_init_hook` (`native/src/hooks.cpp`) sets the time control's period and rate once, after `00593f00`
  builds them, from the `tick_rate` setting (default 30, the console's). Everything that derives from them
  (the tick, the nominal tick, the game-time globals) agrees and nothing changes per frame. (A per-frame tick
  rate was the cause of the shaking in orbit and the world; it is gone.)
- The enhanced main loop (P0021, `enhanced/.../engine/frame/main_loop.cpp`) paces frames by the `fps`
  setting (0, the default: as fast as the renderer and display allow; else 1 / fps) instead of the tick
  period. It is the faithful loop with that one value replaced; `tests/replay/verify_main_loop.py` checks the
  loop against the original and `verify_main_loop_enhanced.py` the pacing.
- Checked (Linux, lavapipe, Earth patrol): the game reaches the world with `fps` unlimited and a 30 Hz tick;
  scripted mouse look turned the facing by its exact amount at every player control update. Software
  rendering runs at about 2.6 frames a second, below the tick, so frames without a tick (the case this
  enables) have not run yet; they need a real GPU.

## When a frame starts (P0087)

The engine works on up to four frames at once: game, render, submission, GPU. It submits a frame only when the GPU
has finished the one before (`device_submit_queued` waits for its label, because what that frame read is written
again). Started as early as possible, frames therefore wait in line whenever the GPU is the slowest, each with the
input it began with.

- Measured (`frame_latency.cpp`): when the frame started, when it was ready for the GPU, when the GPU finished it.
- The next frame starts one GPU frame after the last, later by a fifth of what the last frame's wait exceeds a
  reserve (0.5 ms + a tenth of the GPU's frame), sooner when it waited less (`frame_pace.h`). With `fps` set, the
  later of the two starts holds. When the CPU is the slowest, nothing is held back.
- The GPU's time per frame is measured from when it could begin, so holding frames back never makes it longer. (A
  first version took it from one frame's end to the next and slowed down without end; a second lost frames of
  over a second and did the same.) And once every started frame is done, the next starts whatever was measured.
- The log says it every 15 seconds: `frame delay: ... ms on average from a frame's start (its input) to the GPU
  finishing it`.
- Checked on lavapipe (software rendering, the GPU's work on the CPU, 0.7 s a frame), the character screen, twice
  each way: 2.6 to 2.7 s without, 1.8 to 1.9 s with, at about the same frame time. The Earth patrol in the world, one run
  each way: 13.2 s without, 8.9 s with, 3.7 and 3.5 s a frame. In the model of the test
  (8 ms GPU, 6 ms CPU): 39 to 15 ms at the same frame rate. Not measured on a GPU.
- Not covered: with `vsync = on` a frame also waits for the display, which this doesn't see.

## Systems that assume 30 ticks a second

Code that scales by the tick length adapts by itself. What needs fixing is code that bakes 30 Hz
in: per-tick amounts, tick counts used as time, 30 Hz constants. Each confirmed case is fixed in the
decompiled function and recorded in `records/bugs.tsv` (kind `limit`).

Known:

- Camera kick (weapon recoil), `00900ad0`: applied per tick and scaled by tick / nominal tick, so at
  a higher fixed rate the full kick lands on every tick (measured earlier at 5x the recoil at 144
  ticks a second). `B0001`. Fixed: decompiled (`camera_impulse.cpp`, replay-tested), and the enhanced
  override (P0003) scales by the tick's length in 30 Hz ticks; one second of kick sums the same at 30,
  60, 144 and 240 Hz (to the curve's sampling).

Candidates from a scan of the executable for floating-point constants: 15 uses of 1/30 in 11
functions, to be classified one by one:

- `001c57a0`
- `0052f130`
- `007f24d0`
- `007f3560`
- `007f9590`
- `0082f460`
- `0082f610`
- `0089b1f0`
- `008f8a10`
- `00af9890`
- `00e5d140`

The same scan finds 61 uses of 30.0 in 53 more functions; most are angles, distances and field of
view, so they are only checked where a function also handles time. Integer tick counts (a number of
ticks used as a duration) do not show up in a constant scan; they are found by running at 60 Hz
and following what runs at the wrong speed.
