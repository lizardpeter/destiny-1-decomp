# Late latch

The mouse goes on moving after a frame has read its input. `late_latch` in d1-native.cfg, or the settings panel (F1), says
what is done with that motion:

| `late_latch` | |
|---|---|
| `gpu` (default) | what `cpu` does, and the GPU turns the finished frame's camera once more, right before it draws the scene (P0147) |
| `cpu` | the camera takes the motion up to the moment it is made (P0083, [native-input.md](native-input.md)) |
| `off` | the camera is the input's |

The next frame's input counts the same motion, so the view and the aim stay one: a latched frame only shows earlier what
the next one would.

## What turns

The game puts each shader's constants in one block of memory the GPU reads. Few of them depend on the scene's
camera: in Earth patrol some 220 of a frame's 1,900 stages, 1,700 vec4. `stage_bind` (`0082bd10`) works them
out by a small program from blocks the engine fills (View, Shadow, the model's matrix).

1. `view_facing` (`00920240`) leaves, for the first-person camera (`008e6980`), the mouse's totals that are in it, the turn
   one count gives (sensitivity and zoom), and how far it may turn: 2 degrees, 60 ms at the rate the mouse turns, and twice what came in since the input, at most 12,
   and not past straight up or down.
2. `render_view_final` (`00812d70`) works out the scene's matrices, with the engine's own functions, for five more cameras:
   turned by that most to either side, up or down, and both. It culls with a projection that is as much wider.
3. `stage_bind` runs a stage's program for these five too, if it reads one of the camera's blocks. The six results make each
   constant a quadratic in yaw and pitch (`LatchRow`, 112 bytes).
4. `CameraLatch` (`native/gfx/backend/camera_latch.{h,cpp,comp}`): the input thread writes the mouse's totals to memory the GPU
   sees. A compute shader ahead of the scene's first lists reads them, decides the turn, once for the frame, and writes the
   constants in place. With no motion it writes nothing.

## What doesn't

- The weapon, the HUD and other views (third person, vehicles, cinematics, the controller's look).
- Shadow maps, and what the sun's glare and shafts take as its place on the screen: one frame behind.
- Particles the CPU has already turned to the camera.

## Checked

- `tests/replay/verify_render_view.py`, `verify_shader_constants.py`: the originals; the wider culling; the quadratic against the
  same program run for a camera that is turned, at up to 0.12 radians on both axes: within 0.8% of the constant.
- `verify_view_facing.py`: which camera a latch is for, its counts and limits.
- `camera-latch-test`: the shader on the machine's Vulkan device (skipped without one).
- Earth patrol, software renderer, 640x360: a latched frame against one whose camera really turned as far. Turned by
  0.02 and 0.01 radians, 1.1% of the pixels differ; by 0.05 and 0.04, 4%; not turned, 55% to 65%. Real mouse motion
  (X events): each frame took all the counts that came in after its camera, from the hip and aiming.
- Cost on that machine (2 slow cores): 0.8 to 1 ms of CPU time a frame, over the threads that build the lists.
- Not tested: a real GPU, Windows, the Tower. No measurement of the delay it saves.
