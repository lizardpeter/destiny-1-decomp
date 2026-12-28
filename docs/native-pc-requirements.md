# d1-native: PC requirements (owner direction, 2026-10-14)

These are standing requirements for the native Windows build. The current priority is
**the native renderer**. Everything else on this list must be kept working (or built
toward) while that happens.

## Rendering

- **Native Vulkan renderer.** Replace the embedded shadPS4 renderer by implementing the
  engine's own GPU device layer directly in Vulkan
  (see `docs/native-device-layer.md`). shadPS4 code may be studied
  and reused (for example its GCN → SPIR-V shader translator). It stays the fallback until
  the native path covers everything.
- **Vulkan 1.4 (latest core version).** The native renderer targets Vulkan 1.4 core and
  uses its features directly:
  - dynamic rendering and dynamic rendering local read;
  - synchronization2;
  - push descriptors (core in 1.4; only the camera's late update uses them, draws do not: B0368);
  - maintenance5/6;
  - host image copy where the device exposes it.

  Roadmap 2026 features such as `VK_EXT_descriptor_heap`, which is still provisional, are
  optional extras only, never requirements.
- **No shadPS4 in the end product.** shadPS4 is used only as a reference to learn from,
  plus the temporary fallback while the native path is built. Everything the native renderer
  needs is written in this repo:
  - our own GCN instruction decoder and GCN → SPIR-V shader translator, with our own SPIR-V
    emitter (the game's ~13,700 shaders use only 129 distinct opcodes; see
    `evidence/generated/d1_gcn_isa_census.json`);
  - our own texture detiling and format conversion;
  - our own Vulkan layer.

  No shadPS4 source is copied: it is GPL-2.0 and we want our own implementation.
  Third-party tools such as `spirv-val` are fine for testing but are not runtime
  dependencies.
- **Keep the render resolution option** (`render_resolution` / `D1_RENDER_RESOLUTION`) and
  the window, fullscreen and v-sync options.

## Field of view

- **FOV slider up to at least 120**, matching Modern Warfare (2019), not stopping at
  Destiny 2's ~105.
  - Assumption to verify: MW2019's value is horizontal FOV measured at 16:9. Confirm this
    before implementing, and keep the same convention so the numbers mean the same thing.
- **Groundwork for aim-down-sights FOV scaling**, similar to MW2019's "affected" vs
  "independent" ADS FOV, so aiming doesn't zoom in as much.
  - Lay the groundwork only: find where the game derives the zoomed FOV.
  - Keep the game's native ADS values until we can test in-game.

## Mouse input

- **Sensitivity on the Destiny 2 PC scale.** It's the same scale as MW2019 and
  Overwatch: 1.0 = 0.0066° per mouse count.
- **Default sensitivity 1.5.** At 3200 DPI that is
  360 / (0.0066 × 1.5 × 3200) = 11.36 in = **28.9 cm per 360°**, matching the owner's
  Destiny 2 / MW2019 setup (~29 cm).
  - Implemented: the `sensitivity` key, default 1.5, env `D1_SENSITIVITY`.
  - Older configs' `mouse_sensitivity` used the Source scale (0.022°) and is converted
    automatically.
- **Ultra-low latency; full control of the input chain.**
  - Raw mouse counts go straight into the aim angles (already the case: the player-control
    hook adds yaw/pitch).
  - No translation to stick movement, PS4 pad mappings or any game-side input
    smoothing/acceleration.
  - Keyboard and mouse buttons should drive actions directly rather than through emulated
    pad buttons, wherever the game allows.
  - Minimise the time from input poll to the frame's camera.

## Frame rate

- **Untie frame rate from simulation.** Game speed, physics and animation must not depend
  on fps, so the frame rate can be unlimited while the game still runs correctly.
- Today the game appears to advance a capped step per frame: at ~11 fps it runs in slow
  motion.
- To do after the native renderer.
