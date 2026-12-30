# d1-native — Destiny 1 running natively on an x86-64 host

Transitional native PC port: the original x86-64 game machine code still runs directly
on the host. The default executable uses Vulkan. Windows also has an experimental
[independent Direct3D 12 executable](gfx/dx12/README.md) named `d1-dx12.exe`. The loader still needs the
original `eboot.bin`. No Sony module is loaded: the C and C++ runtime is native.
Recovered functions are being migrated into independently compiled native code. This
is not yet a source-complete standalone game. See the mandatory
[native-only architecture](../docs/native-only-architecture.md).
There is no legacy provider selection for reconstructed resource binding, close/drain/ring,
CBM, FIOS or libc leaf cohorts. Remaining original allocator/layout and platform leaves
are migration blockers, not supported alternatives.

No game files are in this repository. You need your own decrypted 01.33 eboot
and the `/app0` tree (packages etc.).

## Build and run

d1-native builds for **Windows** (x86-64, Windows 10 2004+ / 11) and **Linux** (x86-64).
Either way everything lives in the executable's folder:

```
d1-native(.exe)   the game runtime        d1-native.cfg   settings (written on first run)
d1-backend(.exe)  the replacement server  d1-native.log   log of the last run, backend.log
game/             the installed game      data/           everything the game writes
```

Put the installed 01.33 game (decrypted `eboot.bin`, `packages/`) in `game/`,
or point `game_dir` in `d1-native.cfg` at it, and start `d1-native`. It starts `d1-backend`
from the same folder by itself (`backend = local`). **The game folder is only read**: writes
under `/app0` are refused (EROFS, as on the console) and `data/` must be a separate, non-nested directory. All retail filesystem paths now pass through native asset/data containment and mount-boundary validation.

### Game icon

Both Windows game executables embed [the Tricorn](branding/icons/D1.ico) in 11 sizes
from 16 to 256 pixels. Create shortcuts to the executable to inherit its icon. SDL2
uses that resource for the Windows game window. On Linux the build embeds the 128 px
image for the X11 window. No loose artwork is needed at runtime.

[branding/](branding/) contains the three editable SVGs. After changing the standalone
`D1-Tricorn.svg`, run `native/branding/make-icon.sh` with Inkscape and ImageMagick 7
and commit the updated ICO. The script adds a white edge for dark desktops.

### Windows (cross-compiled from Linux with llvm-mingw)


```bash
cmake -S native -B build/win -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/native/cmake/windows-llvm-mingw.cmake \
      -DLLVM_MINGW=/opt/llvm-mingw -DCMAKE_PREFIX_PATH=/opt/SDL2-2.32.10/x86_64-w64-mingw32 \
      -DCMAKE_BUILD_TYPE=Release
cmake --build build/win
```

It draws with `gfx/renderer/` (see `docs/native-renderer-design.md`), presents to an
SDL2 window (`src/frontend_sdl.cpp`) and needs a Vulkan 1.4 driver.

```bash
# llvm-mingw: https://github.com/mstorsjo/llvm-mingw (ucrt build); SDL2 mingw devel package
# backend
CARGO_TARGET_X86_64_PC_WINDOWS_GNULLVM_LINKER=/opt/llvm-mingw/bin/x86_64-w64-mingw32-clang \
RUSTFLAGS="-C target-feature=+crt-static" \
  cargo build --release --target x86_64-pc-windows-gnullvm --manifest-path backend/Cargo.toml
```

Both executables depend only on DLLs that ship with Windows (UCRT, Winsock, ...); SDL2
and the C++ runtime are linked in. Vulkan is loaded at run time from the GPU driver.

How the Windows port works (`src/os_win.cpp`, `src/os.h`):
- **Calling convention**: the game's code is System V (FreeBSD). Every host function it
  calls has a System V entry point (`guest_entry`/`D1_SYSV`), and every game
  function the host calls is typed `D1_SYSV`; the compiler converts.
- **Thread-local storage**: `mov r64, fs:[0]` (the thread pointer) is rewritten in place to
  `mov r64, gs:[TEB TlsSlots + 8*slot]`, a `TlsAlloc` slot (`game_tls.h`). On Linux it runs as it is.
- **Guest memory**: one placeholder reservation for the guest range (VirtualAlloc2 /
  MapViewOfFile3), so mappings land at exact addresses; direct memory is a pagefile-backed
  section mapped as aliasing views.
- **Faults**: a vectored exception handler serves the renderer's write tracking and crash
  reports. Whatever it lets pass is logged too when nothing handles it (an unhandled exception
  filter), as are `std::terminate` and `abort()`, so a crash always leaves its reason in the log. `scePthreadExit` returns to the thread's start without unwinding game frames.

### Linux

```bash
cmake -S native -B build/native && cmake --build build/native -j     # native Vulkan
cargo build --release --manifest-path backend/Cargo.toml
cp backend/target/release/d1-backend build/native/
build/native/d1-native            # or: --game /path/to/CUSA00219 --data ./data
```

### Settings

On first run d1-native writes `<data>/d1-native.cfg` (or the file given with `--config`)
with commented defaults. Environment variables override it:

| setting | env | values |
|---|---|---|
| `window_width`, `window_height` | `D1_WINDOW_SIZE=1920x1080` | window size in pixels (default 1280x720); the picture is scaled to fit, letterboxed |
| `fullscreen` | `D1_FULLSCREEN=exclusive` | `borderless` (default): fullscreen at the desktop's resolution and refresh rate; `exclusive`: the display to itself (VK_EXT_full_screen_exclusive), at `refresh_rate`; `window`: `window_width` x `window_height`. F11 or Alt+Enter goes between a window and fullscreen while running |
| `refresh_rate` | `D1_REFRESH_RATE=240` | exclusive fullscreen's refresh rate; 0 (default): the highest the display has at the desktop's resolution |
| `overlay` | `D1_OVERLAY=1` | stats overlay (FPS, frame time, where a frame's time goes, render and window resolution, v-sync, GPU, game state); F3 toggles it while running. See the frame timing diagnostics below. |
| `render_resolution` | `D1_RENDER_RESOLUTION=2560x1440` | the game's own internal resolution (1920x1080 on the console): the display buffers, the UI and the 3D scene, whatever the size (P0145) |
| `vsync` | `D1_VSYNC` | `off-tearing` (default: Immediate, lowest latency, may tear), `off` (Mailbox: newest frame at the next refresh, no tearing), `on` (Fifo) |
| `low_latency` | `D1_LOW_LATENCY=reflex` | what keeps frames from waiting in line for the GPU with old input: `auto` (default: `built-in`), `reflex`, `reflex-boost`, `anti-lag`, `built-in`, `off` ([low-latency.md](../docs/low-latency.md)) |
| `late_latch` | `D1_LATE_LATCH=cpu` | what is done with the mouse's motion after a frame has read its input: `gpu` (default: the camera takes it, and the GPU turns the picture's camera once more right before it draws), `cpu` (only the camera), `off` ([docs/late-latch.md](../docs/late-latch.md)) |
| `fps` | `D1_FPS` | frame-rate cap: 0 = unlimited (default). Frames are paced apart from the simulation: look and the camera follow the mouse every frame, the world advances on its own tick |
| `motion_blur` | `D1_MOTION_BLUR=1` | the console's motion blur: towards the edges of the picture, while the view turns or moves (default: off, P0232) |
| `tick_rate` | `D1_TICK_RATE` | simulation ticks per second (default 120; the console's is 30; 30-1000). Speeds and times are the same at any rate ([frame-scheduler.md](../docs/frame-scheduler.md)). Lower it if the processor can't keep up; the same for everyone in a fireteam |
| `aim` | `D1_AIM=toggle` | aim down sights: `hold` (default) or `toggle` (press to aim, press again to stop) |
| `discord`, `discord_app_id` | `D1_DISCORD=0`, `D1_DISCORD_APP_ID` | Discord Rich Presence over Discord's local IPC socket; needs the Discord desktop app and an application id |

F1 opens a settings panel over the picture (`settings_menu.h`): the screen mode, refresh rate, render resolution, v-sync, low
latency mode, late latch, frame limit, field of view, mouse and aiming, world updates and the stats overlay, with the arrow keys or the mouse.
Changes apply at once and are written to `d1-native.cfg` with its comments kept; F1, Esc or the controller's B close it. The render
resolution and world updates say that they need a restart. An environment variable still wins over the file at the next
start. The game's own Settings screen is unchanged.

### Environment

| env | effect |
|---|---|
| `D1_TIMING_TRACE=1` | (research) in the world, log every frame's game time outputs (elapsed, tick dt, tick count) and the player update's dt / nominal / facing and camera kicks |
| `D1_SEMA_BROADCAST=1` | (research) semaphore signals wake every waiter (the old behaviour) instead of only as many as the count allows |
| `D1_TRACE_CALLS=off[:n][/a[+bytes]],...` | (research) log the first n calls (default 20) of up to 16 eboot functions (hex offsets): six integer arguments, return value and caller; `/a` also dumps the memory argument a (0-5) points at before the call (default 0x80 bytes). Only for functions with at most six integer / pointer arguments |
| `D1_GAME_LOG=1` or `=<substring>` | re-enable the engine's own logging (stripped thresholds in release) and print it |
| `D1_FOV=<degrees>` (`fov` in `d1-native.cfg`) | field of view; 72 is the console's. Applied at the game camera before culling, so the wider view is filled in; aiming down sights zooms by the same ratio as before |
| `D1_AUTOPRESS=<s>` | tap Cross for 100 ms every `<s>` seconds (no host input yet) |
| `D1_PAD_FILE=<path>` | (testing) a controller another program holds: seven 32-bit words read at every poll (button bits, left stick x y, right stick x y, left and right trigger as floats; `native_controller.cpp`) |
| `D1_WATCHDOG=<s>` | after `<s>` seconds dump every guest thread's call stack, call counts and GPU stats, then exit |
| `D1_BYPASS=prereq,transport` | research hooks: report failed bootflow prerequisites as satisfied; report the DemonWare transport as started |
| `D1_NET=link` | report a connected interface, give the game real host sockets and a signed-in PSN user; DNS is refused |
| `D1_BACKEND=<host>` | replacement backend server (implies `D1_NET=link`): Bungie, DemonWare and PSN hostnames resolve to it, all others are refused; HTTP(S) requests to those services go to it as plain HTTP on `D1_BACKEND_HTTP_PORT` (default 8080) with the original `Host` header |
| `D1_NET_ID=<n>` | run as console 10.0.2.`<n>` (4..254): sockets bind to 127.0.0.`<n>`, so several instances on one PC reach each other (co-op testing) |
| `D1_PEEK=off,*off` / `D1_POKE=secs:off+delta=value;…` | research aids: dump / write eboot-relative memory (`*` dereferences a pointer) |

Native renderer (`native/gfx`): the native asset loader is mandatory; engine objects hold their native resources. Static geometry uses exact-epoch ownership and ordered device-local preparation; diagnostics cannot disable that lifetime contract.

| env | effect |
|---|---|
| `D1_GPU=<n>` | use the n-th Vulkan device |
| Legacy frame skipping | Removed: all submitted frames execute on the native renderer; no fabricated occlusion results |
| Native device | Required; startup fails if the native renderer or required device hooks cannot be installed. The retail submit boundary associates engine record addresses with native lists, not packet tokens |
| Early recording | Retail device adapter now records only in actual submit order, including the original close-time completion labels. Parallel native secondary command recording remains enabled |
| `D1_NG_LOG_FEEDBACK=1` / `D1_NG_LOG_SNAPS=1` / `D1_NG_LOG_DMA_TEX=1` | (diagnostics) draws that sample their own render targets / the target copies made for them / copy-queue writes into texture memory |
| `D1_NG_ASYNC=0` | record and submit on the game's submitting thread (default: a separate GPU queue thread, at most 2 flips ahead) |
| `D1_NG_RING_SYSMEM=1` | keep the upload ring in system memory (default: device-local host-visible memory when the GPU offers it) |
| `D1_NG_FRAMES_IN_FLIGHT=<n>` | frames the CPU may record ahead of the GPU (default 2) |
| `D1_NG_CHECK_LIFETIME=1` | test switch: checks that every geometry allocation a draw binds is allocated, and is not freed while a recording that bound it is recording, recorded or in flight; violations logged as `LIFETIME`, the number checked in the statistics ("lifetime check") |
| `D1_NG_GENERAL_LAYOUT=1` or `0` | render targets always in the one general image layout, or never; unset: only where the driver says that costs nothing |
| `D1_NG_GPU_TIMING=1` | optional GPU submission timestamp spans, collected after fences complete; logs summed/mean/max spans (not utilization, spans can overlap). |
| `D1_PC_PTHREAD_KEYS=1` | experimental native guest key registry with a single host exit-notification key; guest destructor/cancellation behavior still needs live validation |
| `D1_NATIVE_FRAME_TRACE=1` | optional scheduler instrumentation: observe published 0x591D40 frame records, including follow-up steps and aggregate timing channels; reports every 10 seconds. |
| `D1_NG_READBACK=<pixels>` | largest never-sampled render target written back to guest memory for the CPU (default 4096, 0 off); `D1_NG_LOG_READBACK=1` lists the decisions |
| `D1_NG_STATS=1` | renderer statistics every 5 s instead of 15 s, plus frame timing distributions every 15 s |
| `D1_NG_FRAMES=<dir>` + `D1_NG_DUMP_EVERY=<n>` / `D1_NG_TARGETS=1` / `D1_NG_TARGETS_MAXPIX=<n>` | write presented frames (and the render targets a frame used) as PPM |
| `D1_NG_SNAP=<state prefix>:<s>` | `<s>` seconds after the game enters that state: draw every frame and dump the next; `D1_NG_SNAP_FRAMES=<n>` dumps n more frames |
| `D1_NG_ID_MAP=1` | G-buffer shaders that output black write their shader object's address bytes instead (who draws the black pixels) |
| `D1_NG_PROBE=<ps>:<v>,<v>,<v>,<v>` | that pixel shader's MRT0 gets those VGPRs as they are at the final export |
| `D1_NG_SKIP_PS=<ps>,..` / `D1_NG_GETLOD0=1` / `D1_NG_LANE_BRANCH=1` | experiments: leave pixel shaders out, IMAGE_GET_LOD returns 0, per-lane SCC/VCC branches |
| `D1_VK_VALIDATION=1` | Khronos validation layer |

## Frame timing diagnostics

The frame watcher logs two more lines
every 15 seconds (P0178). Each line includes sample count, mean, median,
95th percentile and 99th percentile in milliseconds. The percentiles use the
nearest rank. The watcher reuses recorded timestamps after GPU completion.

- `frame starts` measures elapsed time between starts of frames observed by
  the watcher. FPS here is 1,000 divided by the mean interval. It measures
  engine cadence. For display pacing, also capture presentation timestamps.
- `frame start to first ready` measures elapsed time from the input boundary
  to the first ready work for that frame, or handoff if the ready stamp is
  absent. It includes scheduling and waits. It can exclude later CPU work.
  The separate `frame delay` line extends to observed GPU completion.

To compare two builds, keep the same save, view, hardware, driver, resolution,
frame cap, tick rate, sync and latency settings. Use a warmed scene and exclude
loading and cutscenes. Alternate builds and compare several complete windows
from each. Record the build IDs and counts. Keep per-window percentiles
separate, since averaging them cannot recover a whole-run percentile.
For earlier revisions without P0178, apply just the timing diagnostics to both
builds before comparing those lines.

## How it works

| piece | file | notes |
|---|---|---|
| ELF-SCE loader | `src/loader.cpp` | maps modules at fixed bases (eboot `0x800000000`, prx `0x900000000+`) |
| linker | `src/runtime.cpp` | resolves imports to game-module exports, host functions (by NID), or logging stubs that return 0; applies RELATIVE / 64 / GLOB_DAT / JUMP_SLOT / DTPMOD64 relocations |
| TLS | `src/runtime.cpp` | PS4 code reads its TCB with `mov r64, fs:[0]` (2,542 sites); the loader rewrites the prefix to GS and each guest thread gets its own TCB with the static TLS block below it |
| guest frames | `src/runtime.cpp` | guest code walks frame-pointer chains (allocation call-stack capture); calls into the guest start from a terminal frame |
| kernel | `src/engine_memory.cpp`, `src/host_sync.cpp`, `src/lock_sites.cpp` | memory (direct memory is a sparse memfd so aliases share pages), time, files (`/app0` → `--app0`), modules, threads, mutex/cond/rwlock, semaphores, event flags |
| GPU | `src/presenter.cpp` | Retail event/flip ABI adapter; native Vulkan only. No PM4 interpreter or external renderer bridge. |
| audio | `src/native_audio.cpp`, `src/pc_audio_mix.h`, `src/audio_wasapi.cpp`, `src/audio_sdl.cpp` | the PC audio device under Wwise's sinks (P0085); `D1_AUDIO=0`: no sound, `D1_AUDIO_DUMP=<file>`: the game's mix as raw floats. |
| voice chat | `src/native_voice.cpp`, `src/voice_chat.h`, `src/voice_wasapi.cpp`, `src/voice_sdl.cpp` | microphone, Opus and headset under the engine's voice functions (P0098). Tests: `D1_VOICE_MIC=<file>` is the microphone (raw 32-bit float, 48 kHz mono, over and over, the key held), `D1_VOICE_DUMP=<file>` gets what the headset would play |
| input / services / net | `src/hle_input.cpp`, `src/hle_services.cpp`, `src/hle_net.cpp` | one connected pad, user/system services, libSceLibcInternal subset, network reported as unavailable |
| game hooks | `src/hooks.cpp` | eboot-specific patches (01.33 offsets only) |

## Input

Keyboard and mouse play natively with PC key bindings (Destiny 2's PC defaults), and the
game's button prompts show the bound keys ("Hold [E]", "[Space] Continue") while you play
on keyboard and mouse; they switch back to controller buttons when a controller is used.
Clicking in the window captures the mouse (F2 or switching away releases it), and mouse
motion goes straight into the game's aim as raw counts, without stick emulation (see
"Mouse look" below).

The keyboard and mouse are never turned into controller input. On Windows a thread of their
own reads them with raw input (WM_INPUT: device counts, no pointer acceleration, every key
and button event); the game stops with an error if Windows refuses raw input, rather than
falling back to the cursor. The bindings drive the game's own abstract actions (the 21
buttons and the move axes that `input_abstraction_update` builds), as a device of their own
next to a controller: whichever is in use drives the player (docs/native-input.md, P0019).
The action names in the table below say which controller button each one stands for.

| key | action (what the game sees) |
|---|---|
| W A S D | move (left stick) |
| mouse | look (raw, see below) |
| left / right mouse | fire (R2) / aim (L2) |
| Space | jump (Cross) |
| Left Ctrl | crouch (Circle) |
| Left Shift | sprint (L3) |
| R | reload (Square, tapped) |
| E | interact (Square, held) |
| C / Q / F | melee (R1) / grenade (L1) / super (L1+R1) |
| 1 / 2 / 3 | primary / special / heavy weapon (direct: d1-native taps or holds Triangle until the weapon is out) |
| mouse wheel, ` | switch weapon (Triangle tapped) |
| Tab / M | Ghost (touch pad held) / Director (touch pad tapped) |
| I | Character screen (Options) |
| Esc | menu (Options) |
| Backspace / Enter | back (Circle) / confirm (Cross) |
| arrows | emotes (D-pad) |

Every binding can be changed in `d1-native.cfg` (`bind_<action> = <key>, <key>`; the
commented list in the file has all actions, their defaults, and raw `pad_*` buttons;
`none` unbinds). `prompts = auto | keyboard | controller` picks the prompt style.

How it works: the game's text is built from localized string parts, and button glyphs are
private-use characters (U+E000..U+E021) in parts of their own, drawn by the UI font as
DualShock 4 buttons. d1-native reimplements the part decoder (eboot 0x8D5530) and swaps a
glyph part for the key bound to the matching action, growing the text run it decodes into
(docs/findings-log.md, 2026-10-17).

### Mouse look

The game's look runs input abstraction (0x926910) -> player control (0x91B500), which ends
with this frame's yaw and pitch deltas in radians. Both are reconstructed (`src/`), and their
enhanced versions take the mouse through the engine's own per-frame look path (P0020,
docs/native-input.md): the counts in radians become the per-frame look deltas, so the mouse
skips every stick stage (no quantization, curve, acceleration or dead zone) and gets no aim
friction, while the zoom slowdown, camera kick, moving platforms and recoil apply as the game
applies them. Counts come from raw input (WM_INPUT on Windows, SDL relative mode elsewhere)
with no OS pointer acceleration. A controller keeps working alongside, with the console's aim
assist. Settings in `d1-native.cfg`:

| setting | default | meaning |
|---|---|---|
| `sensitivity` | 1.5 | Destiny 2 PC scale (same as Modern Warfare 2019): 1.0 = 0.0066 degrees per count; 1.5 at 3200 DPI = 28.9 cm/360. Older configs' `mouse_sensitivity` (Source scale, 0.022) is converted |
| `mouse_invert` | false | inverted vertical look |
| `mouse_zoom_scale` | 1.0 | 1 = the game's own aim-down-sights slowdown, 0 = none |

Game controllers work through SDL's controller mapping (hot-plug supported). Any Vulkan 1.3 device works, including lavapipe.

The x86-64 host CPU must support AVX2, BMI1, MOVBE and LZCNT (Haswell / Zen or
newer).

## Status

With `d1-backend` standing in for Bungie's servers, the game boots, signs in, creates or loads a
character, flies to orbit and loads activities (Tower, patrols, story, strikes), drawn by the native
Vulkan renderer. Current renderer work and measured numbers are in `docs/native-renderer-design.md`;
the history of how each stage was reached is in `docs/findings-log.md`.

Licence note: `native/` and `backend/` contain only new code.
