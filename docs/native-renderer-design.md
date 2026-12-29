# Native renderer design (Vulkan 1.4, no shadPS4)

## The files (2026-12-27)

`nrender.cpp` and `native_gfx.cpp` in the dated sections below are these files now.

| `native/gfx/` | |
|---|---|
| `render_api.h` | what the game calls |
| `renderer/renderer.h` | the renderer's shared state, how a frame goes through it, and its locks |
| `renderer/device.cpp` | the device, buffers and images, the constant memory, start-up |
| `renderer/lists.cpp`, `draws.cpp`, `passes.cpp`, `attachment_reads.cpp` | the engine's calls as Vulkan commands: lists, the whole path of a draw, render passes and clears, draws that sample their own pass |
| `renderer/pipelines.cpp`, `shaders.cpp`, `render_states.cpp` | pipelines and what they are made of |
| `renderer/textures.cpp`, `buffers.cpp`, `targets.cpp`, `uploads.cpp` | resources, and the ring their contents go through |
| `renderer/submission.cpp`, `present.cpp`, `queries.cpp` | command buffers to the GPU and what may be reused, frames to the window, occlusion |
| `renderer/api.cpp`, `stats.cpp` | the calls of `render_api.h`; figures for the log |
| `backend/render_sync.h` | when the GPU must wait: every barrier between passes, copies and the engine's sync calls (tests/render_sync_test.cpp) |
| `backend/video_memory.h`, `gpu_memory.h` | how much video memory this game may use and how full it is, whether the CPU reaches it (Resizable BAR); the blocks images live in (tests/video_memory_test.cpp) |
| `backend/window_chain.h`, `window_frames.h`, `display_output.h` | the window's swapchain, its images handed to frames, notices and scaling (tests/window_frames_test.cpp) |
| `backend/` (the rest) | parts that know nothing of a frame: memory, images, descriptors, samplers, shader library, window, latency |
| `../src/device/` | the engine's side: what its overridden device layer calls (`device_lists.h`), the contexts' state worked out for a draw, their lists, the constant memory, submission |
| `assets/texture_asset.h` | a package's texture, read as it loads: header to a PC description, tiled bytes to rows (tests/texture_asset_test.cpp) |

The renderer's files are compiled as one, and the device's (unity builds, `native/CMakeLists.txt`): a draw takes some
500 ns and goes through several of them. Each also compiles by itself.

### Video memory (P0218)

- The limit is the system's own figure for this game (`VK_EXT_memory_budget`), asked for four times a second; four fifths of
  the card without it. `D1_NG_VRAM_MB` sets a smaller one, to see what happens past it.
- The engine drops a texture's sharpest mip to stay inside the console's memory. The image keeps it, and shows it, while there is room.
- From 80% full, textures that come without their sharpest mip are made without room for it. From 90%, images are made again
  without it (a quarter of the memory): first those that never had it, then those the engine let go, longest ago first; from
  97% also those it wants. Down to 86%, 256 textures at a look. Empty 256 MiB blocks go back to the driver.
- With Resizable BAR, or an integrated GPU, a loaded model's data is written straight into video memory; else through a
  staging page and a GPU copy. The log's first video memory line says which.
- Render targets don't share memory with each other yet.

### Frames to the window (P0219)

- A frame begins in one of the window's own images when it has the window's size, the brightness setting is at its default and
  vsync is off. The engine's last passes and its HUD then draw into the window; nothing is copied.
- Otherwise it is rendered in an image of ours and put in the window at the end: scaled, or through the brightness curve. With
  vsync a frame's image is asked for as late as possible, so that no finished frame waits in line behind another.
- Images are acquired ahead, right after a frame is shown and without waiting; none free means that frame goes the other way.
- A swapchain that has to go (a new size, another mode) stays until the frames begun in its images are over.

What is still in the console's form, and is converted once: shader programs (at the first start, stored) and the
packages' textures (header and tiling, as each loads). The engine's own names for formats (data and number format codes)
are used at its calls (`formats.h`).

Status 2026-10-14:
- The device layer is mapped: see `D1_NATIVE_RENDERER_DEVICE_LAYER_2026-10-14.md`.
- Our own GCN decoder, SPIR-V builder and translator are done: all 384 shaders seen in-world
  translate with no remarks and pass `spirv-val`.
- This file is the plan for the runtime side.

## Status 2026-10-14 (evening): the native renderer draws the game

`D1_NATIVE_GFX=render` (with `D1_RENDERER=0`) runs the game on the null GPU and executes every
draw with our own Vulkan renderer (`gfx/nrender.cpp`, capture in `src/native_gfx.cpp`). No
shadPS4 code runs. Every 60th frame was drawn on lavapipe; in-world frames are complete
(geometry, deferred lighting, sky, post-processing, HUD).

### How a draw is captured (device object fields, eboot 01.33)

| Field | Content |
|---|---|
| `+0x1D28` / `+0x1D30` | VS object / PS object (null PS: depth-only) |
| `+0x1D60` | vertex declaration: count, strides per stream at `+4`, elements at `+0x10` (fmt `+0x14`, offset `+0x18`, stream `+0x19`) |
| `+0x1D78[s]` / `+0x1DF8[s]` | stream handle / offset; V#s are built with the engine's own `0xF7CF90` |
| `+0x1E78 + stage*0x80` | T# pointers (Gnm stage 1 = PS, 2 = VS). **Copied at record time**: the engine builds some T#s in temporary memory |
| `+0x2278` / `+0x22F8` | S# pointers, PS / VS (copied too) |
| `+0x25D0` (24 bytes) | the fixed-function state in no graphics API's numbers (`NativeFixedState`, `native/src/native_fixed_state.h`): cull, depth bias, depth test/write/compare, stencil faces and the reference and masks a draw sets, blend factors and ops, the colour write mask. The console build kept six register words here (PA_CL_CLIP_CNTL, PA_SU_SC_MODE_CNTL, CB_BLEND0_CONTROL, DB_DEPTH_CONTROL, DB_STENCIL_CONTROL, DB_STENCILREFMASK); the enhanced setters write native state instead, and the engine itself only copies the bytes as a block |
| `+0x25BC` | raster index: polygon offset = table `0x15D2424` (`+0`×2 offset, `+4`×32 slope) |
| `+0x2578..+0x258C` | viewport x, y, w, h, znear, zfar |
| `+0x26B0` / `+0x26E4 + i*0x2C` | Gnm DepthRenderTarget / RenderTarget[5] |

Constant buffers are not cached in the device: `alloc_constants` (`0x7DF630`) is hooked and
the returned pointer and size are kept per device, stage and slot.

| Hook | Notes |
|---|---|
| `0x7E15D0` draw_indexed | index buffer object `+0x1D70`: address `+0x30`, 32-bit if `+0x38` |
| `0x7E16A0` draw_indexed_instanced | sets the instance count around its draw_indexed call |
| `0x7E17C0` / `0x7E1710` | draw / draw_instanced |
| `0x7E1840` | draw from the engine's shared 16-bit index buffer (`**device`) |
| `0x7E1960` | inline vertices (copied; V# bases become offsets into the copy) |
| `0x7E2A00` clear(flags) | bits 2..5 color MRT 0..3 (color at `+0x40`), 0x40 depth (`+0x20`, stored as 1−z unless `+0x24`), 0x80 stencil (`+0x25`) |
| `0x7DEC20` set_vertex_buffer | record count per stream (handles with bit 31 use 14 pool bits) |

Primitive table `0x15D13C0`: engine prim 0..7 → 1, 2, 3, 4, 5, 6, 0x11 (rect list), 0x13 (quad list).

Internal passes that only manage CMASK / HTILE (`0x7E2390` fast-clear eliminate, `0x7E08A0`,
`0x7E0AE0`, `0x7DF850`) need nothing: our targets have no compression metadata.

### Ordering

Each record keeps the DCB write position when it was made. At `sceGnmSubmitCommandBuffers`
the submitted DCBs (and the INDIRECT_BUFFERs they call) give address ranges; the records inside
them are executed in (range, position) order, synchronously.

### Rendering

- Shaders: our translator; PS inputs are remapped from the Gnm semantic tables (PS input
  semantics u16 after the usage slots; VS export semantics u16 `{semantic, outIndex}`).
- Fetch shaders read per-instance streams with the instance id (v3): those bindings use
  instance rate.
- Rect lists: a generated geometry shader finds the right-angle corner (opposite the longest
  edge) and emits the fourth. Quad lists: indices rebuilt. Cube coordinates (s, t, face) are
  turned back into directions.
- Render targets are our images keyed by (address, format, size, slices); a T# whose base is a
  target samples it. Layered targets (CB_COLOR_VIEW slice range, e.g. the 32×32×32 grading
  LUT) are 3D images rendered slice by slice.
- Debugging: `D1_NG_FRAMES` + `D1_NG_DUMP_EVERY`, `D1_NG_TARGETS` (every target of a written
  frame).

## What runs where

```
engine threads (4 recording threads, 5 device objects)
  device API hooks (draw, bind, state, constants, targets)   <- record Vulkan directly
      |  one primary VkCommandBuffer per device command buffer (begin 0x7DCEC0 .. end 0x7DD060)
      v
sceGnmSubmitCommandBuffers / SubmitAndFlip (game's submission order)
  - map each submitted DCB to its recorded VkCommandBuffer
  - vkQueueSubmit2 in that order, with a timeline semaphore value per submission
  - the DCB is still scanned for the packets the CPU depends on (EOP / RELEASE_MEM labels,
    WRITE_DATA); they are applied when the GPU work actually completes
completion thread
  - waits on the timeline semaphore, then writes labels and raises the EOP / flip events
present
  - the flip's video-out buffer is a native image -> blit to the swapchain (window, overlay)
```

## Resources (created once, never looked up per draw)

| Engine object | Native object | Notes |
|---|---|---|
| shader object (VS / PS) | `VkShaderModule` (from the shader library: converted before the game starts) | The vertex shader is keyed with its fetch shader. Variants by texture shape and format. |
| VS + PS + vertex decl + blend / depth / raster / stencil index + target formats + primitive | `VkPipeline` (cached; pipeline cache on disk) | ~400 per frame in-world. Built on compile threads, never on a draw thread; known combinations are queued at load. |
| texture `T#` (pointer to a stable engine object) | `VkImage` + view | Detiled on first use; refreshed when the engine streams new data in. |
| render target / depth target | `VkImage` (render target + sampled) | Same memory is aliased by the engine. Keyed by (address, format, size), so aliasing creates a separate image only when the description differs. |
| vertex / index buffer handle | `VkBuffer` | Imported guest memory (`VK_EXT_external_memory_host`) where possible, else copied with page-write tracking. |
| `alloc_constants` | slice of our persistently mapped upload ring | We return our own pointer: the engine writes straight into GPU-visible memory; the ring is recycled by our fences. |

## Descriptors

(The first design; native-shaders.md, "Binding model", has what is built.) Push descriptors (core in Vulkan 1.4), set 0 for the VS and set 1 for the PS:
- binding = texture slot;
- 16 + sampler slot;
- 32 + constant buffer slot.

The device layer already skips redundant binds; we push only what changed before each draw.

## Milestones

1. **Vulkan bootstrap.** Our own loader, instance and device (1.4; dynamic rendering, sync2,
   maintenance5), plus the swapchain in the existing window. The null GPU
   keeps the game running.
2. **Clears and present.** The render-target / clear passes and the flip go to native images,
   so a solid frame reaches the window.
3. **UI.** Textured quads: textures, samplers, constant ring, the simplest pipelines.
4. **Menus and the class screen.**
5. **World.** G-buffer, lighting, shadows, post: every remaining pass, compared frame by frame
   against the shadPS4 reference path.
6. **Remove the shadPS4 renderer** from the build.

## Checks at each step

- Every compiled shader passes `spirv-val` (now: `d1-shadertool recompile <corpus>` with
  `D1_VK_VALIDATION=1`, over every program in the packages) and matches its GCN original
  (`d1-shadertool check`; docs/native-shaders.md).
- Native frames are compared against the shadPS4 path on the same scene (lavapipe locally,
  `D1_RENDER_EVERY` for in-world).
- Per-frame CPU cost goes in the perf overlay: the target is ~1–2 µs per draw on the engine's
  own recording threads.

## Status 2026-10-17: from capture-and-convert to the native device layer

Measured on the user's RTX 5090 (test-19, Earth patrol, ~3,900 draws a frame): the renderer
thread spends ~10.4 ms a frame converting captured draws (commands 3.6, pipeline 2.5,
descriptors 1.25, geometry 1-3 ms) and the game's frame is 13-19 ms. Today's state:

1. **No Gnm on the draw path (done, test-21).** Draws are captured at the device API
   (`docs/gpu-device-layer.md`) and the engine's Gnm draw code (CUE preDraw / postDraw,
   draw packets) no longer runs; recording threads queue their records in per-thread inboxes
   (no shared lock). State setters and events still go through Gnmx / PM4, so the null GPU
   still answers labels, EOP, occlusion dumps and DMA from the command buffers, and the
   (range, position) ordering above still holds.
2. **Parallel recording (next).** Split `Renderer::draw` into
   - *resolve*: everything that touches shared caches - pipeline (memoized), shader modules,
     image views, samplers, geometry cache entries, ring copies of constants - producing a
     plain `ResolvedDraw` (pipeline + layout, vertex / index bindings, descriptor writes,
     viewport, scissor, stencil, depth bias, predication slot);
   - *record*: `vkCmd*` calls from a `ResolvedDraw` only, with the redundant-state filter.
   Then record runs of plain draws inside one render pass in parallel: each run goes to a
   secondary command buffer recorded on a worker thread (inheritance: the pass's
   `VkCommandBufferInheritanceRenderingInfo`), the primary keeps pass begins / ends, clears,
   queries, predication, DMA / WRITE_DATA events and `vkCmdExecuteCommands` in order.
   Resolve is made thread-safe next (read-mostly caches behind shared locks, creation under
   an exclusive lock, per-worker ring regions) so that it runs in the workers too.
3. **Recording on the engine's own threads (after 2).** Each device context (main + 6
   workers, `G+0x10` / `G+0x2910+i*0x2860`) gets a recorder; a command list
   (`cmdlist_begin 0x7DCCE0` / `cmdlist_begin_inherit 0x7DD6A0` .. `cmdlist_end 0x7DCEC0`)
   becomes one primary command buffer recorded as the engine calls the device API, submitted
   in the engine's order by `device_submit_queued 0x7DD060`. Needs, from the device layer
   instead of PM4: occlusion (`0x7E12C0` / `0x7E1390`), the GPU copy queue (`0x7DACF0`),
   labels / EOP the CPU waits on (`0x7EF3A0`, `G+0xB8/BC`), and the constant-buffer bindings
   the constant update engine shares between contexts (a worker list sees the main
   context's bindings as of its submission point: snapshot them at `0x7DD6A0`).
4. **Persistent resources by engine handle.** Vertex / index buffers by tag handle
   (`set_vertex_stream 0x7DEC20`, `set_index_buffer 0x7DEE30`), textures by their tag's T#
   pointer, uploaded when loaded or streamed (descriptor patch sites `0x7D3BA0..0x7D6220`,
   copy queue) instead of write-watching guest memory.

Each step stays behind a switch with the previous path as fallback, and is checked against
frame dumps of the patrol and orbit scenes (`wrun.sh`, `orbrun.sh`) before it ships.

## Status 2026-10-18: lists recorded on the engine's threads (step 3 above)

`D1_ND_RECORD` (default on): every command list is recorded into its own Vulkan command
buffer by the engine thread that ends it (`cmdlist_end 0x7DCEC0` /
`cmdlist_end_and_submit 0x7DE950`, before the engine's own end runs). The GPU queue thread
only fills late constant buffers and submits the recorded command buffers in the engine's
submission order.

- **Recorders.** All per-recording state (command buffer, pass, state filter, queries,
  predication) is a `Recorder`; `rc()` is the calling thread's. Each submission slot has its
  own command pool. Slots are Idle / Recording / Recorded / Inflight.
- **Locking.** The renderer lock is held for everything that changes shared state: target
  set-up, pass changes, clears, queries, readbacks. It is released while runs of plain draws
  record, which take it only on cache misses. Each recording thread keeps its own pipeline
  cache, keyed by `targets_gen` (addresses whose sampled image changes kind use the shared
  memo). The flip releases the lock while waiting for the GPU and while presenting.
- **Uploads.** Texture uploads and new targets go to one shared upload slot, submitted
  before the next recorded lists (and before any list executed the old way).
- **Lifetimes.** Dropped images and geometry regions wait in a graveyard tagged with the
  recording sequence. They are freed once no slot that began at or before that tag is still
  in use. The ring's oldest live allocation is the minimum over the slots in use.
- **Constant buffers across lists.** The constant engine's bindings carry across command
  buffers. Measured with `D1_ND_CB_CHECK`: almost every draw of the worker contexts uses
  bindings made by lists submitted before it. A snapshot at list begin (in list-end order)
  disagrees for ~80% of them, so these bindings are only known at submission. A draw's slot
  that its list did not bind before it gets `addr = kLateCb | stage << 4 | slot`. The list
  reads one ring region per such slot, filled at submission from the bindings in effect
  when the list starts. An unbinding inside the list counts as a binding: the draw then
  keeps the buffer it captured, exactly the rule of the replay at submission. (A dark cloud
  over the aurora seen while fixing this turned out to be the sky's weather: it varies between
  runs on every path.)
- **CPU-visible events.** DMA is done at record time (in order with the list's draws) and
  again at submission. WRITE_DATA (labels) is done at submission only.
- Checked against the old path on patrol and orbit (frame dumps): differences match the
  run-to-run noise (wind, flickering lamps, idle animation).

## Status 2026-10-18 (later): GPU resources by the engine's own events (step 4 above)

See `docs/gpu-resources.md`. The core resource manager's graphics callbacks are wrapped:
bind, re-point, release, move and mip changes. Every texture, vertex buffer and index buffer
object gets an id and an epoch.

- **Draws** carry the identity per T# slot, vertex element and index buffer.
- **Renderer keys:** textures by identity plus the T# without its base address; buffers as
  whole-buffer copies by identity.
- **No write tracking:** neither is write-protected nor version-checked. After an event, the
  contents are compared once, so a move keeps the GPU copy.
- **Loader thread:** uploads resources when the engine binds or moves them, as a PC engine
  uploads at load.
  - Textures are detiled without the renderer lock and committed into the shared upload slot.
  - Work for a resource that changed again meanwhile is dropped.
- **Dynamic memory** (historical: this was the state then) kept write tracking: the engine's own
  CPU-written textures and inline vertices. Write tracking is gone since; the engine's writers report
  their writes (below), and the vertex buffers the engine writes live in memory the GPU reads in place
  (P0048, docs/native-port-plan.md "Engine-written vertex buffers").
- **Measured** (patrol, lavapipe): per frame, write faults 50 -> 5, geometry uploads 8.4 -> 0.9
  MiB, texture copies 11.3 -> 4.8 MiB; geometry memory 271 -> 48 MiB.
- Orbit loading: 2,061 textures and 5,310 buffers were uploaded ahead of use and 10,380 moves
  kept without a re-upload.
- Frames match the old path within run-to-run noise.

## Status 2026-10-18: render-target feedback loops and copy-queue texture writes (test-29)

Two causes of the Intel Arc glitches (flickering sky, lights and textures; corrupted HUD text)
found in the code. Neither shows on lavapipe, which renders draws in order through memory.

- **Feedback loops.** Lighting, decals and the sky sample the depth target and a 640x360
  color target while those are bound for rendering. GCN reads them from memory (the DB / CB
  caches are not coherent with texture reads). In Vulkan it is undefined, and real GPUs with
  compressed depth and color (Intel's HiZ / CCS most of all) return garbage that changes every
  frame.
  - A draw that samples an attachment of its pass is checked before it is recorded
    (`read_attachments`).
  - A sampled attachment the draw does not write is read in place: Vulkan allows it while no
    command of the render pass instance writes it. The pass is split when a later draw writes
    it, or when an earlier one did.
  - An attachment the run also writes is copied first, and the draws sample the copy (as GCN
    reads the contents from before the pass). Copies stay valid within one command buffer
    until something writes the attachment.
  - Patrol: about 13 copies per frame, mostly tiny (1x1, 16x12, 32x32); one 640x360 color
    target and a few depth copies. Orbit: one depth copy per frame.
  - Later (P0036 and after) most of those copies went: an attachment a run only samples is read
    in place (stored with `VK_ATTACHMENT_STORE_OP_NONE`), and since then two more cases are read
    in place, as a PC game does:
    - **Depth sampled while the stencil is written.** Vulkan keeps the two aspects' attachments
      apart (`pDepthAttachment` / `pStencilAttachment`, one view), so the instance stores the
      depth aspect with `STORE_OP_NONE` and the stencil as usual, and the draws sample the depth
      aspect in place. A later run that writes depth splits the pass, as for any attachment read
      in place. Earth patrol: about 330 such runs per stats interval in the world, none copied.
    - **Local reads.** Decals (five pixel shaders) sample the G-buffer target they write, at the
      fragment's own pixel: `uv = position * (1/width, 1/height)` from a constant buffer. That is
      a Vulkan 1.4 local read (`dynamicRenderingLocalRead`, required by 1.4 and now by the
      renderer): the slot becomes an input attachment (set 2, `InputAttachmentIndex` = the colour
      attachment), read with `subpassLoad`, and a framebuffer-local barrier (`BY_REGION`, colour
      attachment writes to input-attachment reads) inside the pass makes the earlier draws'
      writes visible. No copy and no break in the pass.
      - The recompiler proves the own-pixel read (`gcn::Result::own_pixel_mask`): the
        coordinate registers' last writes before the read, with no branch landing between, no
        loop around the read and no EXEC change, are the position input times a constant loaded
        from a constant buffer (sampled), or the position input converted to integers (loads).
        native/tests/own_pixel_test.cpp checks it on hand-encoded programs, including the cases it
        must refuse.
      - At the draw the renderer checks the constants against the image: 1/width and 1/height
        within 1/512 of a texel at the far edge (the sample then lands on the texel's centre),
        and that the slot's view is the image unchanged (2D, level 0, float, no swizzle). Only
        then is the slot a local read (`local_read_run`, `own_pixel_slot`).
      - Colour targets carry `VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT`.
      Earth patrol: 450-480 such draws per stats interval in the world; copies 150 -> 30.
      (Two over-approximations had kept one decal shader out: an image read writing five VGPRs
      whatever its component mask, and a `ds_swizzle` taken to write any VGPR.)
    - About 30 copies per interval remain, from runs the local-read check does not take
      (counted in the statistics by reason); a read of another pixel of the target being written
      is a copy on a PC too.
- **Copy-queue writes into textures.** The engine streams mips and glyphs with DMA_DATA
  before the draws that use them. The renderer prepared a list's textures (`pre_pass`) before
  executing its copies, so draws saw the old contents. On the engine-resource path a copy into
  a resource texture triggered no reload at all (contents only change with resource events,
  except for these copies).
  - Now the copies run first (`run_copies`, both for recorded lists and at submission), and
    every texture whose memory they write is marked stale and copied again at its next use:
    about 3 per second in patrol.

## Status 2026-10-18 (later): what behaves differently on a real GPU (test-30)

test-29 did not fix the Arc glitches. A review for undefined Vulkan behaviour and for timing
and thread-count dependence found these (lavapipe forgives all of them):

- **Stale resource-registry entries.** Entries were never removed. After a pool was freed or
  relocated, memory at an old object address (often UI T#s built in scratch memory) still
  mapped to the old resource id. Its texture key could match the old texture, and CPU writes
  to it were then never checked. `resreg::get` now keeps the event's handle and rejects the
  entry when the handle names another address. About 130 rejections in an orbit run here.
  Texture hits also require the same base address.
- **Comparison samplers.** S# compare functions became `compareEnable`, but the shaders compare
  themselves with a plain sample. That is undefined; Intel returns garbage (shadows, lights).
  Compare is never enabled now.
- **FMA contraction.** Float add, sub, mul and div are `NoContraction` (GCN rounds every
  result), and `gl_Position` is `Invariant`. A depth pre-pass and a colour pass of the same
  geometry now agree exactly (depth-equal tests: sky, Earth, decals). A pixel shader that neither
  discards nor writes depth has nothing to agree on: its `v_mad` is one `Fma` (`recompile()`).
- **Depth bounds.** The engine's `set_depth_bounds` (007de710) reached no Vulkan state, so each shadow
  cascade was drawn over the whole screen (B0370). It is dynamic state now (`backend/dynamic_state.h`).
- **Clears.** A clear of a pass's whole targets, before anything is drawn in it, is how the pass loads
  them (`begin_pass`); the others are `vkCmdClearAttachments`.
- **Images** are never of a mutable format (each view has the image's own), and `VK_KHR_unified_image_layouts`
  is asked for where offered: both let a driver keep a target compressed in the one layout, GENERAL.
- Where it is not offered (Intel's Windows driver 101.9261), a render target is in the layout of its use: attached, copied, or at rest,
  where shaders may read it (`Image::rest`, `RenderSync::order`). Every command buffer finds and leaves all at rest, so lists are still
  recorded apart. A colour target its pass only samples is left out of the pass (`VK_EXT_dynamic_rendering_unused_attachments`; without
  that extension only depth targets change layout). Textures and the window's images stay in GENERAL. `D1_NG_GENERAL_LAYOUT=1` keeps
  everything there, `0` does not, whatever the driver offers: for comparing the two. No gain has been measured yet.
- **End-of-pipe labels.** EOP label writes (32/64-bit and GPU-clock) and the EOP interrupt used
  to happen at submission, before readbacks and occlusion counts reached memory. They now run
  on a completion thread (`ng::after_gpu`) once the timeline semaphore passes the submission.
- **Cross-list ordering.** Lists run in submission order, not the order they were recorded in.
  New render targets and snapshot images are created and cleared in the upload slot
  (`to_upload_slot`), which is submitted before every list recorded later. They are never
  created inside a render pass.
- **Smaller fixes:**
  - Float-to-int conversions saturate and NaN becomes 0, as on GCN; `v_fract` stays below 1.0.
  - Formats without linear filtering get a NEAREST sampler.
  - Anisotropic filtering as the S# asks for it: an XY filter of 2 or 3 (anisotropic point or
    bilinear) with a ratio above 1x (word 0 bits 9-11: 1x to 16x) gives `anisotropyEnable` at that
    ratio, capped by the GPU's limit. Until this, every sampler filtered without anisotropy, and
    filter mode 2 was taken as bilinear. On the character screen 2 of the 10 samplers are
    anisotropic.
  - LOD bias is clamped to 15.99.
  - Dual-source blend factors fall back to the first output; blending is enabled only where the
    format supports it.
  - Readbacks mark textures over the same memory stale.

Validation: the latest Khronos validation layer (1.4.328, built from source) reports no errors
on Earth patrol. Synchronization validation reported no hazards either, but it also missed a
known feedback loop, so its coverage of this renderer is unproven. All translated shaders pass
`spirv-val`.

## Status 2026-10-18 (evening): the corrupted UI text (test-31)

The RTX 5090 log showed the same text corruption as the Arc, so it was not GPU-specific.
Letters were swapped one for one ("NAX MODE", "SgbVFTKY" for SKYWATCH), which is what a stale
glyph cache looks like.

- `D1_NG_LOG_TEXUSE` showed the UI's text shaders sampling a 512x512 R8 texture at
  `0x562A60000` and a 512x1 table at `0x562A5F000`. Both are CPU-written memory and not engine
  resources.
- The engine writes new glyphs into them directly, with no lock or unlock call. Opening the
  Ghost in patrol (`D1_STATE_PRESS=activity:in_world:p@40+60`) logged "dynamic texture
  0x562a60000 changed without an event".
- Since test-28 dropped page protection, nothing noticed those writes.
- Fix:
  - CPU-written (non-resource) textures are hash-compared with guest memory once per
    submission.
  - Each recorded list keeps their T#s and hashes (`Sub::dyn`); `submit_recorded` compares
    again and copies a changed one again, in place, in the upload slot.
  - Announced CPU writes also make engine-resource textures over them stale.
- Locally, the scene renders correctly with the check on and with it off
  (`D1_NG_DYN_CHECK=0`): lavapipe is slow enough that the glyphs are always written before the
  list is recorded. On a fast machine they are not.
- Completion results (occlusion counts, readbacks) and end-of-pipe labels are now written
  without the renderer's lock. The per-slot state `serial << 2 | {pending, writing, written}`
  lets the completion thread and `retire_one` take each submission once, in order.


## Status 2026-11-23: native bindless draw path, persistent full-mip streaming, pipeline spec pre-warming & FOV unlock

Replaced the emulator-style per-draw descriptor/register translator path with a finished-object bindless draw path, eliminated texture streaming `VkImage` churn and submesh VB drops, persisted pipeline specs for zero-miss warm runs, and unlocked the first-person world camera FOV:

- **Global bindless descriptor table (`set = 0`)**:
  - Bindings `0..11`: sampled image arrays (`uint32_t(TexDim) * 3 + tex_kind`, 16,384 views each).
  - Binding `12`: sampler array (1,024 samplers).
  - Binding `13`: upload ring storage buffer (`uint32_t data[]`, clamped to `maxStorageBufferRange`).
  - Push constants (`8` bytes): `{ uint32_t vs_table_off; uint32_t ps_table_off; }` indexing each stage's 32-dword resource table in the ring buffer (`dwords 0..15` = constant buffer dword offsets; `dwords 16..31` = `view_id | (sampler_id << 16)`).
- **Persistent full-mip texture streaming (`0x7D4480` `texture_mips`) & frame-based eviction**:
  - Streamed engine textures (`tag + 0x34` `has_hi_mip != 0`) allocate one permanent `VkImage` for their lifetime at authored full dimensions (`tag + 0x28..0x2A` `full_w x full_h`, `tag + 0x31` `full_mips`), keyed solely by engine resource ID (`res >> 32`).
  - Low-mip chains (`1..full_mips-1`) and streamed hi-mip `0` are uploaded in place into their respective destination mip levels (`dst_lv = 1..full_mips-1` from `low_base`, `dst_lv = 0` from `hi_base`), while `texture_view` switches the visible mip range via `VkImageView` `baseMipLevel` (`img->resident_base_level`, `1` vs `0`).
  - `evict_textures()` now tracks frame count (`st.frames`) rather than submission count (`submit_seq`, ~28 submissions/frame) and never evicts textures whose handle remains live in `resreg`, fixing the `10,501 / 13,713` (lavapipe) and `22,702 / 31,330` (Intel Arc) streaming drop churn.
- **Zero-miss warm pipeline cache (`native_pipelines.bin.specs`) & active-slot shader/pipeline keys**:
  - Fixed `resreg` resource type mapping from `0x7D2E80`: type `8` (`0x7D4B90`) is the pixel shader (corrected 2026-12-16; it was taken for a texture kind), type `9` (`0x7D48C0`) the vertex shader; types `12 & 13` (`0x7D49F0`) are bound rarely (3 times in a run). Shaders are native shaders taken at their bind (docs/native-port-plan.md).
  - `Renderer::shader()` and `pipe_key()` now mask `dims[0..15]`, `kinds[0..15]`, and `dr.tex_sig[0..1]` strictly to the shader's active `res.tex_mask` (and exclude `dr.tex_mask[0..1]`), preventing leftover textures in unused device slots from creating duplicate `Shader*` or `pipe_memo` misses.
  - Added persistent `DiskPipeSpec` serialization (`native_pipelines.bin.specs` saved alongside `VkPipelineCache`) and `warm_shader_specs()` on the loader thread so all seen pipelines warm-build off the draw path (`0` memo misses on a second run of the same scene).
- **Submesh vertex declaration preservation (`0x845DE0` / `0x7DEB70`) & lock-free parallel list recording**:
  - `DevState::vb_handle[32]` preserves bound vertex buffer handles across `0x7DEB70` (`set_vertex_decl`, which resets `dev + 0x1D78[0..31] = 0xFFFFFFFF` between submeshes of the same mesh in `0x845DE0` without re-calling `set_vertex_buffer`), fixing the `1,041` false `"null vertex buffer"` submesh skips per frame in Earth Patrol.
  - `record_list()` no longer calls `resolve_draw_resources()` twice per draw, `rec_ring()` takes `Renderer::m` for a list recorder's ring chunk (it had its own `ring_m`, which raced with every other `ring_alloc()` caller, all under `m`: two allocations could overlap, and a full ring retired submissions without `m`), and `par_draws` counts parallel list draws.
- **First-person world camera FOV unlock (`fov` in `d1-native.cfg`, `D1_FOV`, default `72`)**:
  - Added `key == "fov"` and `D1_FOV` parsing in `native/src/settings.cpp`.
  - Replaced `0x526FE0` (default world camera horizontal FOV in radians) and `0x5270E0` (first-person base world horizontal FOV in radians before ADS zoom division in `0xBD3BF0`) in `native/src/hooks.cpp`, updating the world camera and visibility culling frustum (`0x8EFAB0` -> `DAT_0273c3e0 + 0x4ac`) before frustum culling while leaving weapon viewmodel FOV (`0x737C80` -> `DAT_0273c3e0 + 0x554`) unchanged and ADS zoom proportional.
  - Sprinting has a view angle of its own in the data (72 to 77 degrees, `006c0250`), which took the setting's place: at 105 the view fell to 72. It is scaled the same way now (P0228).


## Pipelines: built ahead on compile threads, never skipped

The user's Windows log (Intel Arc) showed 17 hitches of 80-250 ms in-world, each on a frame that built new
pipelines, shaders and textures. Pipelines were built with `vkCreateGraphicsPipelines` on the draw thread,
under `pipe_m`.

- `pipeline_resolve` fills a `PipelineJob` (the create info and everything it points at, copied) and queues it
  for the compile threads (1-4, a quarter of the hardware threads). Whoever *claims* a pending pipeline builds
  it: a compile thread working ahead (the recorded specs queued at load), or the draw that needs it now, which
  builds it itself rather than wait for the queue (`pipeline_now`, counted in `st.waiting_pipeline`). If a
  compile thread is already building it, the draw waits for that one build.
- **Draws are never skipped for a pipeline that can be built.** test-55/56 skipped a draw while its pipeline
  was pending: on the user's Arc that made the whole screen and textures flicker black and garbled, because a
  skipped draw in a pass (G-buffer, lighting, post-processing, a full-screen composite) leaves its target
  stale or empty for the passes after it. Not drawing the frame correctly is worse than a late frame.
- The cache files are saved when the count of *built* pipelines moves.
- Slow-frame lines give the time spent: `new pipelines N (ms), shaders N (ms), textures N (MiB, ms)`.

On the user's Arc (test-56, second run with the caches): 3,805 of 3,817 shaders came from the shader cache, all
pipeline builds together took 0.8 s for 1,625 pipelines (about 0.5 ms each), and the remaining in-world
hitches were texture uploads (for example 24 MiB in 52.8 ms in one frame).

## Shaders are converted before the game starts

No shader is converted while the game is played. `backend/shader_library.{h,cpp}` holds the game's shaders as
SPIR-V in one file, `data\shader_cache\native_pipelines.bin.shaders`:

- **Filled at the first start** (`d1::pkg::prepare_shaders`, native/src/package_scan.cpp), on every core,
  before anything is drawn; the window's title shows how far it is. Once per build of the recompiler (marker
  `converted`; the file starts with the recompiler's id, a SHA-256 of its sources and the C++ compiler, so a
  build that does not change them keeps the file). Measured on two cores, packages
  already in memory: 27,003 programs, 33,527 shaders with their variants, in 9.5 s (with cold files, longer by
  the reading).
- **The engine's built-in shaders** (embedded in the executable, not in the packages) are converted when the
  engine builds them, at device creation (`ng::engine_shader_built`).
- **In the variants they are drawn with.** A shader's SPIR-V depends on the shapes and number formats of its
  textures and on which vertex inputs are integers. The console read those from descriptors at each draw; the
  draw used to supply them here too, so 4% of the shaders of a patrol were converted in the frame that needed
  them. They follow from the program itself ([native-shaders.md](native-shaders.md), "What a program reads").
- **Named by content**: code, fetch shader, header, variant. A draw's lookup is a hash and a module creation.
- **The file**: chunks, each an index and its records, every record packed on its own (zstd). Starting reads the
  indexes only; a lookup reads and unpacks one shader. Packing about 1 MiB of them together was smaller (166 MiB
  against 261) but cost 870 us a lookup instead of 51, in the frame that needs it (measured on lavapipe's
  machine). A chunk cut short by a crash is dropped. `shader-library-test`.

Should a draw still need something the library lacks, it is converted there, added, counted (`converted while
playing` in the log's `shaders:` line) and named in the log: each one is a gap to close.

- **Fetch shaders are hashed by their instructions only.** The size field before a vertex shader's fetch shader
  counts whole allocation units; after its last instruction (`s_setpc_b64` back to the vertex shader) is padding
  the engine never writes, which differs from run to run (garbage in one run, zeros in the next). Hashing it
  gave the same vertex shader a new identity every run *and within a run*, so 4,419 of 4,704 vertex shader
  hashes differed between two runs: the shader library could not hit, and recorded pipeline specs (which name
  the VS by hash) never warmed those pipelines. `parse_shader` now ends the fetch shader at its `s_setpc_b64`.

Pipeline builds are what remains slow headless: lavapipe builds one in about 150 ms and keeps no
pipeline cache (its `native_pipelines.bin` is 32 bytes). On the user's Arc they take about 0.5 ms each.
With draws no longer skipped, a headless run in Earth Patrol skips 0 draws.

## Pipelines from parts (VK_EXT_graphics_pipeline_library)

The user's Arc log (test-57) showed the remaining hitches were Intel's driver compiling pipelines: 100-350 ms
for one pipeline that met a shader for the first time, and 20-30 ms for one that only changed render state,
because every pipeline was a full compile of both shaders. test-58 logged the driver's support: graphics
pipeline library with fast linking, extended dynamic state 3, driver 101.9175.

- Graphics pipeline libraries are now **required**; lavapipe, Intel,
  NVIDIA and AMD drivers have them.
- A pipeline is four libraries, each keyed by only what it depends on and built once by whichever thread needs
  it first (`library`, others wait for that build):
  vertex input (bindings, attributes, topology), pre-rasterization (the vertex shader, and the rect-list
  geometry shader), fragment shader (the pixel shader, or none, with the target formats), fragment output
  (target formats and blending). `link_pipeline` fast-links them (no link-time optimisation); the
  optimised pipeline from the same libraries is then built at the end of the compile queue and replaces it
  (`Pipeline::pipeline` is atomic; both stay alive).
- Cull mode, front face, depth bias enable, depth test/write/compare and stencil test/ops are dynamic, set
  per draw from the render state (`DrawState::dyn_key`), so they no longer make new shader compiles.
- Log line: `pipeline parts: N libraries (ms), N fast links (ms), N optimised (ms)`.

Measured headless (lavapipe, Earth Patrol, empty caches): 654 pipelines from 716 libraries (4.6 s, all the
shader compiling), 654 fast links in 3.5 ms total, 0 skipped draws, frames visually unchanged.

## Every shader in the game, read from the packages

To convert every shader before play, d1-native reads the packages itself (`native/src/package_scan.cpp`, Tiger v24 per docs/tiger-package-format.md): the newest
patch of each package holds the tables, blocks come from the patch file their entry names, and compressed
blocks are decoded by the game's own Oodle LZ decoder called in place (`0126c8c0` decoder create with
caller memory, `0126ca00` decode-some; no thread-local state, so any host thread can call it).
Research switch `D1_PKG_SCAN=<secs>` (and `D1_PKG_SCAN_DUMP=<dir>`) logs a census.

Measured (headless, all 822 packages, 148 s with blocks already local): shader headers are entry type 32,
their program type 1 with the same subtype. Distinct programs by subtype: 8 (pixel) 18,305, 9 (vertex)
8,078, 2 155, 11 65, 12 66, 3 3, 18 2 (the other stages); 4, 6 and 7 are not programs (7 is constant data).
Every vertex and pixel shader the running game translated in an Earth Patrol run is one of these programs,
byte for byte (3,226 vertex, 380 pixel; 6 differ, under investigation).

A header's program can be in another package: 668 of the 38,225 vertex and pixel headers (447 pixel, 221
vertex), which the scan follows by package id. (It used to skip them; 12 of them were in Earth patrol.)

How a stored shader becomes the engine's object (what `parse_shader` reads), measured against the
running game:
- pixel: the header is the object; the program address goes in at `+0x08`/`+0x0C` (address >> 8, >> 40).
- vertex: the header is the object; word `+0x00` is the fetch shader's size (low 23 bits), word `+0x04` its
  offset in the program payload (it follows the vertex shader directly), the pointer at `+0x08` is fixed up
  to it; the vertex shader proper (`+0x14`) gets the payload's address like a pixel shader.

## Each shader translated on its own

A pixel shader used to be translated for the vertex shader it ran with (its inputs at that vertex
shader's export indices), so it could not be translated, or compiled into a pipeline library, before the
pair was drawn. Every vertex and pixel shader in the packages uses the parameter semantics 15..22 only
(measured over all 8,078 vertex and 18,305 pixel programs). Shaders whose semantics are all in that range
now pass parameters at location `semantic - 15`: the vertex shader writes its exports there and 0 to the
locations it does not export (a pixel shader reading a parameter its vertex shader lacks reads 0, as
before), exports without a semantic are dropped, and the pixel shader reads its own semantics' locations.
A shader outside the range keeps the pairwise mapping. Headless Earth Patrol: frames unchanged, 3,678
translations (3,728 before: pixel shaders are no longer translated once per vertex shader).

## The driver's part of the first start

`d1::pkg::prepare_shaders` converts every shader and then compiles each into its pipeline library, on every core, before the
game starts; the window shows how far it is. The result goes into the driver's pipeline cache, saved before the marker
(`precompiled`: recompiler and GPU) says so; closing the window saves what is there. Module and library are destroyed again, so
memory stays flat. It works from the library alone (`ng::precompile_shaders`, chunk by chunk).

The second part ran behind the game until B0394. On a player's GTX 970 it took 213 s, on half of the hardware threads, and he
was in a level by then: draws whose shader hadn't had its turn compiled it on the spot, 30 to 200 ms a frame. Measured here
(lavapipe, two cores): 16 s to convert, 47 s to compile, then the title.


## Status 2026-12-14: the corrupted UI text again (test-84 on the Intel Arc)

The test-31 fix had been lost in a later rework: `Sub::dyn` (a list's CPU-written textures, compared
again at submission) was still declared and checked at submission, but nothing filled it any more. And a
CPU-written texture the CPU had written again since its copy (marked stale: the glyph cache writes new
glyphs into its atlas and table from another thread, `h_glyph_upload`) got the placeholder view (black,
alpha 0) from `texture_view`, which the per-thread view cache then kept: with the glyph table as the
placeholder every glyph samples the atlas at texel 0 and draws as its cell's box; with the atlas, the text
disappears. A fast machine hits the window between the pre-pass copy and the draw's resolution often (the
Arc's log: about 500 CPU-written texture resolutions per report, against 0-4 on lavapipe).

- A stale or missing CPU-written texture is copied at the draw, in the upload slot that goes before the
  list (`texture_view`; counted as "copied at the draw").
- Each list records the CPU-written textures it samples (`rc().dyn`) again; at submission one written
  since is copied again ahead of it.
- A placeholder view is never kept in the view cache.

Checked on lavapipe with a probe that marks every CPU-written texture stale right after the pre-pass copy:
the previous code drew the character screen with no text at all; with the fix the text is complete
(2,250 of 2,250 resolutions copied at the draw).

Then made native (P0043): the glyph cache's upload (`glyph_cache_upload`, `008be050`, faithful source and
replay test) updates the atlas's and the glyph table's GPU images itself, at the write
(`native_texture_written`: copied in the upload slot that goes before every later list). Those images are
"written at their source": no memory watching, comparing or copying at a later draw or at submission. The
hook that only announced the write for a later check is gone. The other CPU-written textures got the
same treatment at their writers: the dynamic textures at `dynamic_texture_unlock` (P0046; `native_render_target_written` since P0089) and textures the
engine builds from blocks of others at the end of `texture_build` (P0047, replacing the `h_tile` hook on the
console library's tiler).
