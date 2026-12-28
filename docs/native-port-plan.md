# Native port plan

The goal is a PC game built from source: compiled C++ talking to Windows/Linux, Vulkan and native threads,
with no PS4 executable loaded. The whole executable (about 54,500 functions) cannot be rewritten at once, so
the game keeps running while its subsystems are replaced in a fixed order, each one played and measured
before the next starts. When nothing calls into the original executable any more, it stops being loaded.

The rules in [AGENTS.md](../AGENTS.md) apply: one production implementation per replaced subsystem, no
fallback switches, and nothing counts as done until the full game is built, launched and measured.

## Native backend (start here; decided 2026-12-16)

The renderer built so far is a translator: the engine writes PS4 state into its device struct, native
code captures it into draw records, and `native/gfx/nrender.cpp` replays them as Vulkan. Every
renderer step below this section, up to and including the fixed-function state and texture bindings of
2026-12-16, worked inside that translator. They removed PS4 reads at the draw, but the PS4
representation and the translator remained, so none of it is native, and it is not to be continued.
AGENTS.md ("Native only") says why and what is enforced; `tools/translation_ratchet.py` keeps the
translator from growing.

What carries over: the faithful decompilation of the device layer (`src/.../engine/gfx/`, with replay
tests), GCN-to-SPIR-V shader conversion and its caches, texture detiling and format conversion (as
asset conversion at load or ahead of time), the Vulkan device, memory and pipeline code, the platform
services and the backend.

The device layer becomes the Vulkan backend, in this order. Each step deletes the translator's part it
replaces in the same change (no fallback), lowers the ratchet, and is built, launched and measured:

1. **Resources hold native handles.** The engine's texture, vertex/index buffer and shader creation and
   their bind/repoint/mip/release events create and update the Vulkan image, view, buffer or shader
   module and keep its handle in the engine object (or an engine-owned table indexed by the engine's
   own handle, never by address). No T#/V# is written. Deletes: the resource registry lookups by
   address, `texture_binding`, `native_texture_view` from words, the T# decodes.
2. **Samplers at load.** Done (P0099). Every sampler set comes from the effect VM (`tfx_vm_execute`
   00829300, opcode 0x47 calling set_samplers_ps / _vs / _gs / _es 007df420 / 007df4b0 / 007df5c0 /
   007df540, their only callers), with the pointer opcode 0x49 pushes: a tag's object + 8, the S# stored
   in a sampler tag (class 0x80801A42). The tag system calls a class's callbacks when one of its tags
   loads (`tag_event_dispatch` 000d2660, event 0); the console registers none for samplers. The
   enhanced `graphics_tag_classes_register` (007e7b40) registers one: `nb::Samplers::load` makes the
   VkSamplers and writes their numbers over the S#, so the setters read a number.
3. **A command buffer per engine context.** `cmdlist_begin`/`cmdlist_end` begin and end a Vulkan
   command buffer on the engine's thread; submission follows the engine's own ordering.
4. **Setters and draws record directly.** Shaders, vertex streams, index buffer, constants, textures,
   samplers, fixed-function state and viewport bind or set state on that command buffer; draw calls are
   `vkCmdDraw*` at the call. Deletes: `capture_live`, the Draw record, the replay, the pre-pass and
   resolve.
5. **Render targets placed by the engine.** Render-target memory becomes Vulkan memory; targets are
   images at the engine's own offsets (aliasing as the engine aliases); `set_render_targets` begins
   rendering; the engine's flush/wait/decompress/unbind calls are the barriers. Deletes: targets
   matched by words or address, feedback and hazard guessing, snapshots.
6. **The translator is gone.** Done (2026-12-27): every marker but the size of the files it lived in is 0. Those
   files are the renderer now, one per job (`native/gfx/renderer/`; [the map](native-renderer-design.md#the-files-2026-12-27)).

Order from here (decided 2026-12-16, after steps 1's textures, buffers and shaders):
1. Render targets carry their native image (step 5 first): the engine's record fill
   (`render_target_fill` / `_tsharp`, `native_render_target_filled`) makes the image and writes its id
   into the record's register block and T# (where the console build kept the address, with a mark), so
   the copies the engine passes on by value (`render_target_copy_tsharp`, the device's target block)
   name the image themselves. Deletes `record_target` / `find_desc` / `publish_desc` / `target_for` /
   `stencil_by_base` and the T#-word path for render targets. First: list every engine reader of a
   record's register block and T# words (00f841f0 from 0081c460, the decompress and resolve paths,
   restore_viewport_and_targets) and keep what they read.
   Done in part: each fill of a record writes the fill's number and the record's id into the T#'s
   last word (`0xD2 << 24 | fill << 8 | id`; no console T# uses that word, the engine's own code keeps
   reading the address words it wrote), and the fill names its image (`rec_image[id][fill]`). Every
   copy the engine passes on by value carries the mark; the draw call reads the image from it.
   `find_desc` / `publish_desc` (the T#-word table) are gone. The record id alone was not enough:
   copies outlive a record's release and the id's reuse for another target (about 3,000 releases per
   stats interval in Earth patrol), and resolving those to the id's new image washed the frame out;
   the fill number keeps each copy on the image it was made for.
   Bindings the same way: the fill also marks the record's register block (colour: word 10,
   `0xD3 << 24 | fill << 8 | id`; depth: DB_Z_INFO bits 4-11 = id + 1, DB_STENCIL_INFO bits 1-12 =
   the fill, below TILE_SPLIT 13-15: a first try at bits 4-15 overlapped it and broke the frame), so
   set_render_targets' by-value copies and flushes name the image; `rec_targets` / `reg_key` are gone.
   Earth patrol: about 39,000 bindings per stats interval by mark, 0 blockers, frames the same.
   The image is made from the record itself: its size, slices and memory (+0x04, +0x08, +0x40) and
   the format code the engine's fill took (a Gnm DataFormat the enhanced fill hands over), converted
   once at the fill (`record_image`). Checked against the register-word path over about 100,000
   fills in Earth patrol before that path was deleted: the same image every time. Depth records
   always have a stencil (00819f80 makes both planes).
   Then finished (P0089): the enhanced fills write no PS4 block and no T#. The target fill states what the
   engine asks for (`NativeTargetFill`: id, size, slices, kind, format, memory) and the view fill what users
   sample (`NativeTargetSource`: the target, its stencil plane, or the record's own CPU-written memory), as the
   engine's own branches choose it. The record's colour block, depth block and T# hold the fill's name alone
   (`native_target_mark`), which the engine's copies carry along. `target_for`, `stencil_by_base`, the images and
   targets by address, the ambiguous-address list and the T# decode of render targets are gone.
   Readers of the words were listed first over the whole executable (the callers of every render-target and
   T# accessor of the console library): only the device layer, the record code and the debug capture `0081c460`,
   which ignores what it reads. The memory each allocation takes is still sized by the library (`00819d20`).
   Found so far: outside the device layer (007d/007e, all enhanced), the console library's render
   target functions are called only from the record code (render_target_fill 00819f20 and its helpers
   00819d20, 0081a0e0, 0081a2a0, 0081b500) and 007ca770 (depth-target setters). They use the format
   (00f82b00: CB_COLOR_INFO), pitch (00f82ad0), height (00f82690: word 6), slice view (00f82410) and
   other setters; no library getter returns the base address word, so the base is read inline where it
   is read at all. Next: find those inline reads (word 0 of a colour block, word 3 of a depth block, the
   T#'s word 0) and where the engine copies blocks (the device's target cache, T# copies at +0x65CC),
   then choose where the id and mark go.
   Who reads a record's register blocks and T# (measured: the record pages made inaccessible and
   every access to +0x54..+0xD4 noted, Earth patrol load to physics_join): the target fill and its
   console-library calls (00f7/00f8, 00057e60, 00066dc0, 00079280, 0005b0d0, 000bd400, 00263ef0,
   00c2e290), the record code (0081a2b0 release, 0081a5a0, 0081b500, 0081c4b0 the T# copies),
   `0081b130` (via `00818a50`), and the renderer itself. `0081b130` builds a `RenderTargetSet` from up
   to four colour record ids and a depth record id: it copies each record's colour block (+0x88),
   depth block (+0x54) and T# (+0xB4) by value into the set, and the ids themselves into the set's
   +0x00..+0x0C (colour) and +0xD0 (depth), with the size from +0x04. So the set the engine passes to
   `set_render_targets` already names its records by id: the next step reads the ids there (an
   enhanced `0081b130`, decompiled first), not any copied words. The remaining readers of copied
   words are then `bind_single_rt` (007e0240) and the flush/resolve calls given a block pointer
   (from 0081 code: 007e05c0, 007e0040), which can take the record from the pointer's place in the
   table, and the device's saved state (restore_viewport_and_targets), which can save ids.
   Only after those does the fill stop writing PS4 blocks.
   Confirmed: the device's `target_flags` (+0x27C4, named for what the faithful code does with them)
   are those record ids. Earth patrol, every colour binding at the draw call: 159,829 named the same
   record by the device's id as by the block's mark, none differed; the 19,230 unmarked were display
   buffers. So `set_render_targets` / `cmdlist_begin_inherit` (which restores them from the saved
   state) can hand the renderer record ids directly. The depth record's id is in the set (+0xD0) but
   the device and the saved state keep no copy: it has to be carried by the setter.
   Tried: the setters handing over the device's ids and the binding taking each record's current
   fill. Not equivalent, and it crashed lavapipe (LLVM, a few minutes into the boot) in every run:
   - display buffers are bound with an id too (1), so a display buffer has to be recognised first;
   - the engine builds the target set (`0081b130`) from a record, then refills that record (a new
     image: another format at the same memory) before it binds the set. The set's copy still names
     the old fill, as the console's GPU would render to it; the record's id at the setter names the
     new one. Measured on Earth patrol: about 13,500 of 65,500 bindings differ, all such pairs
     (fill N in the copy, N + 1 at the setter, different images).
   So the fill has to be taken where the engine copies the record, in `0081b130` (decompiled first,
   then an enhanced version that hands the renderer the fills it copied), not at the setter.
   Done: `0081b130` decompiled (replay test, 3,000 cases); the
   enhanced one writes each copied record's fill (fill << 8 | id) into the set's record-id fields,
   which the device and the saved state carry on as they are; `set_render_targets` and the restore
   hand them to the renderer, and the colour bindings, flushes and copies name images by fill. The
   colour block marks are gone; display buffers are recognised first (their id is 1). A fill is now
   each target fill (00819f20), completed by the T# fill after it: reusing a fill whose image had not
   changed washed the frame out (stale T# copies took the new fill's stencil choice). Earth patrol:
   about 41,000 bindings per stats interval by fill, 0 blockers, frame 7.8% from the reference.
   Still by a mark: the depth target after a restore (the saved state keeps no depth id; needs an
   enhanced 007db900, decompiled first), and the T#s.
   The fill bookkeeping is the first piece of the native backend proper: `native/gfx/backend/`
   (render_targets.h/.cpp, its own compilation unit, unit-tested by render-targets-test): which image
   each fill made, fill references, the targets each device's setters named. The renderer calls it;
   nothing in it reads PS4 state. The texture and shader `.inc` files are included into nrender.cpp
   and use the renderer's members, so moving them out only took lines off the count. Engine shaders
   are now `backend/engine_shaders.{h,cpp}` (with the Gnm shader header parser, game data read once at
   the bind); the renderer uses them through the header. Engine textures are next: their image loading
   still needs the renderer's Image and upload code, which move with them.
2. Samplers at load: done (P0099).
3. The setters push the context's state (shaders, layout, streams, textures, samplers, constants,
   viewport, targets) into the native context instead of the draw reading the device struct: deletes the
   device-struct reads.
   Done for the draw state (P0052): every enhanced setter that changes the shaders, vertex layout and
   streams, index buffer, textures, samplers, viewport, polygon-offset preset, draws-on flag or target
   blocks hands the value to the native context (`native_ctx_*`, backend/context: `nb::ContextState`
   per device); the setters that change several (reset, inherit, clear, built-in passes) hand over the
   whole state; set_vertex_layout gained an enhanced version for it. Draws read the native context.
   Checked before the device-struct reads were deleted: the native context against the device struct
   at every draw, 2.6 million draws in Earth patrol, no difference in any part. Device-struct reads by
   native code: 43 -> 10. Left: the device's current context pointer (+0x50: ordering, cue state,
   constant allocation; set by cmdlist_begin/_inherit) and the clear values (+0x20..+0x25, +0x40,
   +0x25EC: written only by gfx_device_init in the device layer; the engine's other writers not yet
   known). The state is still the engine's own representation (object pointers, S#s, register blocks);
   the native handles replace it group by group next (textures and samplers first).
   Samplers (P0053): the sampler setters convert each engine sampler descriptor once, at the first
   setter that names it, into the Vulkan sampler pair it is (backend/samplers: linear, and forced
   nearest for textures that cannot be filtered), and mark the descriptor with the pair's index (word 3
   bits 12-27, which no console S# uses and which are 0 in every one the game data holds); later setters
   read the pair from the mark. The native context holds the pair; draws carry the ids. Gone from the
   draw path: copying, hashing, comparing and decoding the S# words (and the per-thread S# cache).
   Checked: the setter's pair against the descriptor's content converted again at the draw, 3.1 million
   draws in Earth patrol, no difference. Since P0099 the samplers are made when their tags load (step 2),
   and the setters only read their numbers.
   The device's recording context and clear values (P0054): cmdlist_begin, cmdlist_begin_inherit,
   cmdlist_end and the worker's end hand the context they set to the native context
   (`native_ctx_context`; every writer of device+0x50 is one of these: 007ef9c0, which inherit passes
   `&device->context`, only reads it); clear() hands its values to `native_clear` (colour, depth after the
   device's direction, stencil and its write mask). Checked: the native context's pointer against the
   device's at every read, 4.2 million reads in Earth patrol, no difference. Device-struct reads by
   native code: 10 -> 0. Still translates: the context is the engine's GfxContext (its ordering, cue
   state and constant allocator are read through it), not a native command buffer.
   Textures (P0055, P0056): the device's default textures (white and black, 007dc7b0, now decompiled) are
   made native where they are made: the faithful function makes them, then the backend converts each once
   from what it wrote and marks its object with the native id, as assets are (`native_engine_texture_made`).
   The black one is what unbinding binds and materials copy by value; it was 28% of the texture slots that
   went by T# words in Earth patrol. After it, every texture slot in Earth patrol that is not an engine
   texture is a render target's T# (1.38 million slots checked, 0 others). The texture setters resolve the
   engine texture's id at the setter (`ContextState::tex_id`); draws use it. Checked: the setter's id
   against the object's at the draw, 16.8 million slots, no difference. Still translates: render targets
   are sampled through their T# (record mark, swizzle and format decoded at the draw); CPU-written textures
   outside Earth patrol (the glyph caches, menu textures) go by T# words and their address.
   Render targets sampled (P0057): each fill converts its T# once into how it reads the image (channel
   selection, base level, dimension type, number format: `nb::view`, at 0081a330's fill and a T#-only
   record's); the texture setters name the fill a slot's T# carries (`ContextState::tex_ref`, word 7's
   mark); draws carry the fill and that view, and their image is looked up by fill. The draw path no
   longer copies, hashes, compares or decodes a render target's T#. Checked: the slot's T# against its
   fill's view at the draw, and the setter's fill against the T#'s at the draw, 2.1 million samples each
   in Earth patrol, no difference. Still translates: the fill is named by the mark the backend writes
   into the record's T# (word 7), which the engine copies by value.
   Textures the engine's CPU writes (P0058, P0059): the glyph cache's two textures are native textures
   from glyph_cache_create (008bdc10, now decompiled), and its upload hands the new rows to the native
   image (`native_engine_texture_write`); a dynamic texture's unlock writes into the image of its record's
   current fill, the one draws sample. With them, no slot is sampled from T# words: the CPU-texture
   copy cache (copies keyed by T#, their memory watching, the comparison at submission, eviction, the
   copy-queue and CPU-write staleness) is deleted. A slot that names neither an engine texture nor a
   render target's fill is a counted, logged blocker with the placeholder. (P0059 is also a fix: since
   render targets are named by fill, a dynamic texture's CPU data had gone into a copy nothing sampled.)
   Still translates: the dynamic texture's memory is converted from its T#'s layout at the unlock.
   Colour bindings by fill and slice (P0060): the slice a record's colour target renders is the
   engine's own call (`render_target_select_slice`, 0081a2a0, now decompiled; every target fill sets
   every slice again), kept per record by the backend and carried with the fill in the reference
   0081b130 hands the device (bits 20-31: 0 every slice, else slice + 1). The record's image carries its
   channel order from the fill's format code. A record binding reads nothing of its register block
   (only whether the slot is empty); a video-out display buffer is still recognised by its block's
   address. The render-target memory watching (target_current, memory versions) is deleted: nothing
   asked for it once CPU-written textures went.
   Display buffers (P0061): the engine renders a frame into record 1, which present_prepare points at
   that frame's display buffer (00818e20 -> 0081b500, the only caller); the enhanced present_prepare tells
   the backend, which makes it a new fill of record 1 whose image is that buffer's. Display bindings are
   then record bindings by fill, with nothing read from their blocks; the display buffers and their
   images live in backend/displays (flips still name a buffer by the memory the engine registered).
   Depth bindings still named by the block's mark: measured in Earth patrol, 29% of depth bindings
   (4,729 of 16,384) have no device reference and are named only by the fill mark in their block; the
   mark and the reference never disagreed where both existed. They are the lists that begin from a saved
   state (cmdlist_begin_inherit restores the depth block saved by 007db900, which carries no record).
   Next: decompile 007db900 (it copies the device's colour record ids from +0x27c4 into +0x128..+0x134;
   +0x138, between them and the depth block, looks unwritten) and have the enhanced save carry the depth
   reference there, so the inherit names the depth by fill and the depth mark can go.
4. The draw record goes: the context's state is what a draw records from, at the call, on the context's
   command buffer; then the capture side of nrender.cpp is deleted.

Progress:
- Step 1, engine textures (resource types 1-3): done. The engine object carries its native texture's
  id (word 0, marked in word 1's base-high byte, which is 0 in every console T#). Bind and re-point hand
  the asset's memory to the native texture, the resident-mips callback says which mips are there (the
  console library's constructors no longer rebuild a T#), residency is answered natively, a pool
  release ends its textures. The texture builder composes linear mips and hands them over as they are
  (no tiling into engine memory). A draw slot reads the texture's current view by id. Not yet native:
  textures the engine creates itself still get their description from the console library's
  constructor (008bdc10), the dummy texture (026df2b4) and render targets' T#s are still words, and
  vertex/index buffers are held by their objects (P0067); the resource registry is deleted.
- Step 1, vertex and index buffers: draws name a native buffer by the engine's handle (the native table
  is indexed by the handle's pool and element), not by object address and registry identity; a pool
  release ends its buffers; an index buffer's bytes on the CPU come only from the native copy (no
  reading of engine memory at the draw). Not yet native: engine-written vertex buffers are found by
  the address of the memory the renderer gave them, and the registry still tracks buffer objects for
  their sweep; shaders are still found through the registry.
- Step 1, shaders: done. Pixel shaders are resource type 8 (0x7D4B90; it was taken for a texture kind
  before) and vertex shaders type 9 (0x7D48C0). At their bind the native shader takes the description
  and program once and the object carries its id; the engine's built-in shaders (007e4fd0, 007e5120,
  007e5220 and gfx_device_init's inlined pixel shaders) are built with no GPU memory, their programs
  taken from the executable's embedded binaries and the vertex fetch programs from the reconstructed
  fetch shader generator; the ahead-of-time scanner's package copies are described from the scanner's
  own buffer. Draws and translation read native shaders by id: no object header or engine memory is
  read after creation, and no registry identity is used for shaders. Not yet: an id's earlier
  description is kept allocated when the id is reused (a pool release); that memory is not reclaimed.
- Step 4, setters and draws: the target bindings begin the render pass, clears and draws are recorded at
  their calls, and each setter binds its state on the list's command buffer at its call; a draw binds only
  a pipeline whose inputs changed ("Renderer: remaining work", item 2, 2026-12-21). The draw record is gone
  (P0094), and every draw goes one way ("One way to draw" below).

## Next steps (start here)

Where to pick up. Keep this list current, and remove a step when it's done.

1. **Frames and ticks** ([frame-scheduler.md](frame-scheduler.md)). Keyboard, mouse, controller, menu cursor and direct
   weapon selection are native (P0019-P0022, P0081-P0083, [native-input.md](native-input.md)); look and camera run
   every frame. The world keeps its speed at any frame rate (P0130; it ran at the frame rate's before), and its objects,
   their animation and the view are drawn between its last two ticks (P0131, P0137). Next:
   - a run on a real GPU: none of this has had one
   - what isn't drawn between ticks yet: effects, lights on objects, cloth, name plates, cameras of other types
   - what a tick costs: the default is 120 a second (P0139, P0140); not measured on a PC
2. **Renderer: no translation layer.** Agreed with the project owner: nothing between the engine and
   Vulkan translates at runtime. Three parts, done together:
   - **Draws.** The engine's device-context calls record Vulkan directly on the engine's own contexts,
     threads and command lists. No draw capture, no `ng::Draw` records, no replay, no decoding of
     descriptors or register words. "Renderer: remaining work" item 2 below is this.
   - **Resources.** Textures, buffers and render targets are Vulkan objects made at the engine calls that
     create them, bound from the engine's own material and constant structures, not looked up per
     access through a shared table.
     Progress: vertex and index buffers are native buffers held by their objects (P0067); the address-keyed
     resource registry is deleted (P0068); a package pool's resources end at the engine's own pool destroy
     (P0068); the stream and index setters are the engine's own, handing the native context the buffer they
     resolved (P0069); the tag system's resource callbacks are reconstructed (`gfx_resource_bind` /
     `gfx_resource_rebind` and their 13 leaves, `tag_resource_event`, `src/.../gfx/resource_callbacks.cpp`,
     `src/.../tag/tag_resource_event.cpp`) and the high-mip bind / mip apply pair is declared to the renderer
     by the engine's own function (P0071) instead of a return-address check. The callbacks are the engine's
     own (P0073): texture, buffer and shader binds and re-points, the mip callback, the release and the
     residency test produce or update the native object at the call (no T# base, T# rebuild or shader
     program words written); the mip handles' apply and memory-link walk (000e01e0, 000e00d0) are faithful.
     The native callback table, the leaves' native rewrite (`ng::binding::apply`) and the native mip
     replacements are deleted. Resource moves (007d3560 / 007d37b0) are the engine's own code. The engine's
     memory copy queue is the engine's own CPU queue, as a PC engine's would be (P0074): a copy is a
     memmove of host memory at the enqueue (the GPU only reads its own Vulkan copies of that memory), the
     completion runs from the engine's own completion pass, and the label is a host variable; no command
     list, DMA packet or GPU label is made. Next: the texture constructor (00f83530 / 00f83ab0 / 00f89bd0,
     `texture_constructor`) through its engine callers. Measured (Earth patrol to the world, the callers of
     the constructor by return address): 007d3ba0 / 007d3cb0 (the tag system's texture size and create
     callbacks 0254ee58 / 0254ee50: the texture pages texture_build composes into, the runtime gear atlases
     (BC1 unorm, BC5 and BC1 sRGB, 512 to 2048 square, 5 mips; 69 made in the first minutes of Earth patrol,
     all by 000e3870). Reconstructed faithfully (src/.../gfx/texture_pages.cpp, 007d3ba0 / 007d3cb0 /
     007d3350 / 007d32b0). The pages are described natively at creation (P0086). An
     earlier try was held back because the first-person weapon's dyed panels rendered dark where the tree
     without it had them light; dark is what correctly sized pages give, and the light ones came from the wrong
     sizes (the gear textures' note further down). Also found: the tag system's page pipeline (the 000d0xxx state machine,
     000e3f40 / 000e3f60) locks and flags a page through its memory record, so a page cannot be made without
     a memory container until that pipeline is reconstructed), render_target_fill_tsharp (0081a330,
     11, through its faithful body), 0081a480 (5; not reconstructed), glyph_cache_create (008bdc10, 2),
     resolve_depth / copy_depth (007e08a0 / 007e0ae0, 2) and 007e5990 (1; not reconstructed); build_3d is
     not called. Each is to hand the native texture its description (format, size, mips) at the call
     instead of a T#; the render targets' T#s go with the render-target step (their views are still made
     from T# words, `nb::view_of_tsharp`). Packages' stored T#s are game data, converted once at load.
   - **Shaders (option A, chosen).** The game's shaders exist only as compiled GCN code. Each is
     recompiled once, ahead of time, into a proper native shader: structured control flow, values that
     are uniform across a draw kept uniform, and constant buffers bound per draw with the engine's own
     layouts. Each is checked against the original and stored as a build artifact, as the CPU code is
     rebuilt into C++. Option B (hand-written replacement techniques) was not chosen. Design, survey,
     and status: [native-shaders.md](native-shaders.md).
     - Done: the recompiler (`native/gfx/recompile.cpp`) replaced the translator. GCN branches are
       decisions of the whole wave, so they become structured selections and loops on uniform
       conditions; per-lane divergence is EXEC, which becomes per-lane `if` blocks only where it is not
       every lane; registers are function-local values. No dispatch loop, no blanket write masking.
       Every one of the game's 26,363 pixel and vertex programs recompiles and passes the SPIR-V
       validator.
     - Done: the check against the original (`d1-shadertool check`). A GCN interpreter runs the
       original program on the same inputs as the recompiled shader on Vulkan, pixel by pixel. It
       found two errors the old translator also had, both now fixed: constants at literal offsets read
       from garbage (26% of the game's programs), and half overflow became infinity instead of the
       largest half. Vertex programs too (7,807 checked, all match; the vertex check found NaN handling
       in `v_fract` and `v_rsq_clamp`, fixed), and vertex shaders use no subgroup operations (each
       vertex is a wave of one lane), which Vulkan allows only in the stages a device lists. The tool
       also builds for Windows, so the check runs on the owner's GPUs.
     - Done: constant buffers are uniform buffers at the shaders' own slots, bound per draw, and
       texture and sampler indices come from push constants: the per-draw table in the ring and its
       dependent loads are gone (native-shaders.md, "Binding model").
     - Next: textures as descriptors of their own, from the engine's setters (with "Draws" below);
       then the stored, checked artifacts, which end shader work at load time.
   Speed: on the owner's RTX 5090 (tests 70-73, Earth patrol) the frame is GPU-bound, at about 2 us of
   GPU time per draw. Cutting the renderer's own barriers and copies (P0034-P0036) did not change the
   frame rate.
   The translator's output was a suspect: branchy shaders as a dispatch loop over a switch, every
   register a module-global variable, vector writes masked by a lane bit once a shader changed EXEC.
   The recompiler removes all three (per pixel program, on average: 147.7 `OpSelect` down to 30.8,
   48 module-global variables down to 0, SPIR-V 29% smaller). Its effect on the 5090's frame rate is
   pending the owner's measurement. Constants were also read from system memory across PCIe on a
   discrete GPU (now device-local copies), through a per-draw table lookup (now uniform buffers).
   Per-pass GPU timing (`D1_NG_GPU_TIMING=1`) splits the GPU time by kind of pass, and counts the draws
   whose pixel shader has branches. It is the baseline the recompiled shaders are measured against.
   First reading, on lavapipe (a CPU rasteriser, so only the shares mean anything), Earth patrol in the
   world:
   - the 1920x1080 two-target pass with depth (the G-buffer: 15 passes, 1,732 draws a frame) has 44% of
     the pass time;
   - the 1536x1536 depth-only passes (shadow maps: 5,119 draws) have 17%;
   - the full-screen passes (a few draws each) have most of the rest;
   - 7% of draws use a pixel shader with branches.
   The RTX 5090's split is pending the owner's run.
4. **Frame scheduler** (piece 4): frame rate decoupled from the tick (done: P0021), look and camera every
   frame with no interpolation, the world on its own fixed tick drawn between ticks (next). Shared with
   input step 1.
5. **Platform shape** (piece 5): files, libc and the allocator are native. Threads, audio and
   network run on PC APIs, but the game still calls them through Sony-shaped functions we provide.
   These go as the calling game code is reconstructed.
6. **Game code** (piece 6): about 490 of about 56,000 functions are rebuilt in `src/`, most of them the engine's layer below the game (STATUS.md).

**Fixed: intermittent title-screen and bootload hang** (B0208, P0037). An engine bug in the file async
device: a slot waiting for a read buffer was not retried when the same sweep freed one, and nothing woke
the I/O thread again. Cause, evidence and the fix: docs/file-async.md.

On the owner's machine, when there's time to test: run with `$env:D1_NATIVE_FRAME_TRACE=1` and
`$env:D1_NG_GPU_TIMING=1` for GPU timing and a frame trace.

## Renderer: remaining work

State at `7159d8e` (P0026). Every engine device-context function (`007dc180`-`007e5590`) has a faithful
source in `src/` with a replay test and an enhanced override, and none of them calls the console's
graphics library (Gnm/Gnmx) any more. But the overrides still feed the translation layer: a draw call
(`native_draw*` in `native/src/device_lists.h`) is captured into an `ng::Draw` record, and the renderer
(`native/gfx/nrender.cpp`) replays the records into Vulkan later, choosing targets by address and
inferring barriers. What's left is replacing that layer, in this order. Each item lists what it
deletes; nothing is done until the deleted code is gone and the game has been run and measured
("Acceptance" below).

1. **Done: the Gnmx context reset is gone from `device_frame_reset` (`007dcaf0`).** It was kept as a
   blocker because a run without it ended on a black frame. Every Earth patrol run, with or without the
   call and on the build before P0023 too, shows the same black stretch while the world loads (frames
   about 11,400 to 16,200 at 640x360 on lavapipe) and is lit after it; the run without the call renders
   the world lit from frame 17,400 on. The earlier run had simply ended inside that stretch. Nothing in
   d1-native reads the console state `00f8ede0` resets, so the call is deleted. The device layer makes no
   Gnmx call any more.
2. **Draws recorded at the call** (step 3 proper). Each device context owns a Vulkan command buffer,
   begun by `cmdlist_begin` / `cmdlist_begin_inherit` and ended by `cmdlist_end`. `device_submit_queued`
   submits them in the engine's order (P0023 already attaches a native list to each engine
   command-list record and submits in that order). The target-binding calls (P0024) begin dynamic
   rendering on the targets' own images. Each draw (P0025) resolves the pipeline and descriptors from
   the context's state, which the setters (P0026) keep, and records `vkCmdDraw*` immediately.
   `clear`, `dispatch`, `compute_copy` and `draw_fullscreen` work the same way. The main context is
   used by four engine threads in turn (the engine serialises them), so the command buffer belongs to
   the context, not to a thread.
   Progress: a list now owns its command buffer from its first segment and records each segment (the
   draws since the last target binding) when the engine binds new targets, on the engine thread,
   instead of replaying the whole list at its end; `record_list` is gone (`recording_add` /
   `recording_end` in `native/gfx/nrender.cpp`). Earth patrol on lavapipe renders the same, with the
   same 174 passes per frame; engine-thread recording 76 ms per frame against 82. Next: one draw per
   segment, which needs the target and texture lookups to work without the renderer lock.
   Where a list's recording time goes now (Earth patrol, lavapipe, ms per frame of engine-thread time,
   80 in all, 10 of it waiting for the lock), and what replaces each part:
   - draws 34 (no lock): `draw()` rebuilds pipeline keys, geometry and descriptors from each captured
     record. Replaced by recording from the context's state, which the setters already keep (P0026):
     only what changed since the last draw is bound.
   - resolve 7, pre-pass 6 (both partly under the lock): texture views, first-use buffer uploads,
     CPU-written textures and render-target images made at record fills. Engine textures and buffers
     are owned natively already; what is left moves to the engine calls that create the memory
     (record fill, dynamic-texture writes) so a draw only reads finished objects.
   - feedback 6.6 (under the lock): copies of targets a draw samples while rendering into them. Goes
     with step 4 (the engine's own decompress / unbind calls as barriers).
   - texture views 3: the native table lookups, kept per thread.
   - end 2: ending the list's command buffer under the lock; the slot bookkeeping
     becomes per context.
   The lock goes when none of these needs a shared table: then a draw is recorded at its call.
   Measured on the owner's Intel Arc laptop (test-64, Earth patrol): the engine makes 36,000-48,000
   draw calls a frame, and capturing them costs 1.4-1.6 us each, 50-78 ms of engine-thread time a
   frame: three to four times the recording above. In thread CPU time on lavapipe the capture splits
   into record allocation 38 ms, textures/samplers/constants 35, shader and texture resolution 24,
   vertex streams 17, fixed-function state and targets 12 (with the timers' own cost included). Reusing
   the context's resolved bindings while the engine's bound objects stay the same (93% of draws keep
   their textures, 89% their material) saved almost nothing (textures 35 to 31 ms, resolution 24 to
   23): the cost is building a 4 KiB record per draw in memory that is cold by the time it is reused,
   not the lookups. So the draw record goes, not just its lookups: a draw is recorded at its call from
   the context's state, which is the next step.
   Progress: draws are recorded at their call. A draw that needs nothing shared
   (`ng::draw_self_contained`: material resolved, every sampled texture an engine texture with a native
   view, every buffer already native) is recorded straight into the list's open render pass without the
   lock (`recording_draw`), and its record goes back to the thread's own cache for the next call, so the
   record stays hot and the shared free list is not touched. Anything else (draws sampling render
   targets, clears, copies, queries, predication) waits in order and is recorded through
   `recording_add` before the next self-contained draw or at the next target binding. Constant-buffer
   bindings are applied to a draw when it is made, not replayed from list events; a list keeps only
   what its submission does (memory copies, data writes, end-of-pipe labels). The pipeline fast path
   keeps the previous draw's identity by value, since its record is reused. Earth patrol on lavapipe:
   98% of draws take the open-pass path, the frames render the same, and the engine threads' CPU time
   in draw calls, segments and list ends together fell from 440 to 271 ms per (stats) frame against
   `e44e339` (thread CPU clock, same scene, runs back to back); the renderer's own recording wall time
   from 126 to 82 ms, lock wait from 17.7 to 12.0. Still left of this item: the record itself (draws
   are still captured into an `ng::Draw` before recording), the pending path for draws sampling targets
   (goes with step 4), and the per-draw pipeline, geometry and descriptor work in `draw()`, which the
   context's dirty state replaces.
   Progress: each device context now keeps one live draw (`LiveDraw` in `native/src/native_gfx.cpp`),
   the state its setters left, updated in place by each draw call: vertex streams are rebuilt only when
   the declaration or a bound stream changed, a texture or sampler slot only when its descriptor did,
   the fixed-function state only when its inputs did, and the material (`resolve_material`, now in
   parts) only for the parts whose inputs changed. Results that came from the native tables are kept only
   while they have not changed (`ng::material_generation`). No record is allocated or cleared for a draw any more; a draw that
   waits is copied. In Earth patrol 0.1% of draws follow a resource change, 49% bring new vertex
   streams, 7% a changed texture slot and 4% new shaders. Engine-thread CPU time (draw calls,
   target bindings, list ends) 271 -> 211 ms per stats frame against the previous step, frames the
   same.
   What the live state shows next: 70% of draws sample a texture that is not an engine resource (the
   game's render targets: G-buffer, shadow maps, lighting), so they still wait for `recording_add`,
   which finds the target by its surface under the lock. Making those native (a sampled target
   resolved from its surface without the lock, kept per thread, valid while no target changes) is the
   next part of this item and the bulk of what is left of the lock.
   Progress: a draw that samples render targets is now recorded at its call too, into the open pass,
   when this thread has already resolved each target it samples (`sampled_target` and the view caches,
   valid while no target changes), none of them is an attachment of the pass or a depth target's
   stencil, and nothing in the pass reads an attachment in place (`pass_live`, which also now guards
   the self-contained path). `resolve_draw_resources` resolves such a draw without the lock or refuses
   (`refused`), and then the draw waits for the list's next run as before. In Earth patrol about
   7,460 draws per renderer frame are recorded at the call, 5,730 of them sampling targets, about 30
   go through a run, none are refused. Engine-thread CPU time 211 -> 147 ms per stats frame; the
   renderer's recording time 75 -> 57 ms, lock wait 14.6 -> 10.2 ms, frames the same. Left of the
   lock: targets made at record fills and first bindings, CPU-written textures (`apply_cpu_writes`,
   uploads in the pre-pass), feedback copies, and list ends.
   Progress: the fixed-function state is no longer register words. The engine's state setters
   (`set_blend_preset`, `set_depth_preset`, `set_poly_offset_preset`, `set_depth_bounds`,
   `set_stencil_preset`, `set_stencil_ref`, `reset_device_state`, `draw_fullscreen`, the depth-bounds
   restore in `cmdlist_begin_inherit`) used to pack the engine's preset rows into the six GPU register
   words the console build keeps at `+0x25D0`, through the Gnm bit-packing helpers, and every draw
   decoded them again (`convert_state`, `stencil_dynamic`). The setters now convert each preset row to
   Vulkan values once, when it is set, into the same 24 bytes (`NativeFixedState`), including the
   stencil reference and masks Vulkan needs (the console's AND/OR/XOR ops worked out at the setter);
   the draw copies those fields into its pipeline state. Deleted: the Gnm helper calls, `convert_state`,
   `stencil_dynamic`, the interning by register words, the blend-table read per draw. Checked by
   `fixed-state-test` (random setter sequences against the register-word path).
   Progress: vertex streams are no longer console descriptors. A draw's streams used to be packed into
   V# words (the Gnm vertex-buffer leaf) from the engine's declaration and bound buffer, then decoded
   again for the pipeline's vertex input, its key, the stream bindings and the persistent pipeline
   specs. Each stream is now its address, stride, record count and the data and number formats the
   engine's format word names (`ng::VertexStream`, `vertex_stream` in native/gfx/native_buffer_binding.h,
   checked over all 65,536 format words by native-buffer-binding-test). The persistent pipeline specs
   change with it (`.specs.v4`; the old file is not read, the specs fill again as the game is played).
   Progress (2026-12-19): the list path holds no records. A draw or clear is the context's live draw,
   recorded at its call either into the open pass (`recording_draw`) or under the lock
   (`recording_add`, one item, no arrays); nothing else is a `Draw` any more. Sync points, target
   copies, occlusion dumps and predication are recorded at their calls (`recording_sync`,
   `recording_copy`, `recording_zpass`, `recording_predicate`, sharing `Renderer::ListScope`), and a
   list's memory writes are its own items (`nd::Item`: a DMA copy or an end-of-pipe label) done at its
   submission. Deleted with it: the draw pool and its free lists, `apply_memory_writes`/`run_copies`,
   indexed-draw batching across followers, the never-used recording workers and secondary command
   buffers, the non-list draw path, the CPU geometry fallbacks in `draw()` (index scans for vertex
   ranges, engine memory copied into the ring, CPU quad expansion; measured 0 bytes per frame in Earth
   patrol: geometry is native buffers or a BLOCKER, quad lists use a fixed quad index buffer), and
   `capture_live`'s per-draw slot and stream comparisons: the setters mark what changed
   (`ContextState::tex_dirty`, `streams_dirty`), so the engine's layout memory is no longer compared.
   Still translates: `capture_live` (per call fields), `resolve_material`, `pre_pass` (target images
   and geometry uploads), `resolve_draw_resources`, `feedback_snapshots`, the `ng::Draw` record itself.
   Progress (2026-12-19, later): the setters write the context's draw (`nb::ContextState::draw`):
   textures, samplers, shaders, viewport and constant buffers at their calls, so a draw call no longer
   copies or merges them. A render-target fill's sampled view is made when the fill gets its view
   (`publish_view`) and named by fill (`nb::sampled`); the per-draw view lookup and its cache are gone.
   Vertex layouts are native objects made where the engine makes them (P0064: vertex_layout_create
   007e5860, the only constructor, and vertex_layout_destroy 007e58f0): the engine's header, then each
   element's vertex format converted once. Streams take their formats from the layout; the engine's
   format words are not decoded on the draw path. Next: vertex and index buffers native where the
   engine's resources come in (the registry's tag loads and vertex_buffer_create), so stream capture
   stops resolving handles to the engine's buffer objects and engine-written buffers stop being
   recognised by address (`dynamic_at`).
   Progress (2026-12-21): passes begin at the engine's target bindings, and the setters' state is bound at
   the setters. `set_render_targets`, `bind_single_rt` and `restore_viewport_and_targets` begin the list's
   render pass on the targets' images at their call (`recording_targets`), clears are recorded into it at
   theirs (`recording_clear`). Each engine setter then binds its part on the list's command buffer at its
   call (`ng::recording_bind`, `Renderer::emit`): vertex streams (layout, set_vertex_stream), the index
   buffer, constant buffers (a descriptor set each time they change), texture and sampler indices (push constants), the
   dynamic fixed-function state (the enhanced fixed-function setters hand their `NativeFixedState` over at
   each change, P0084) and the viewport. A setter that sets what is already set binds nothing; state set
   while no pass is open is bound when the next pass begins (`pass_begun`). A draw call is
   `vkCmdDraw*` at the call, after binding a pipeline only when a setter changed what it is made of
   (shaders, the streams' formats, the textures' kinds, the fixed state) or the draw's primitive or the
   pass's formats differ: a pipeline is a product of several setters and the draw's own primitive, so it
   cannot be bound by any one setter. Deleted: `Renderer::draw()` (the per-draw rebuild of pipeline key,
   geometry and descriptors), the live draw (`LiveDraw`, `resolve_live`) and `capture_live`'s per-draw
   fixed-state, stream and target work, the previous-draw pipeline identity, the per-draw timers. Draws
   that need the lock (`recording_add`: feedback copies, buffers not yet uploaded, a pass to open) bind
   everything when their pass begins, with their own views (`resolve_draw_resources` now adds only a
   run's own: local reads, snapshots, the placeholder), and the setters' views are taken again after.
   Passes that open at the binding needed three ordering fixes, all of them for draws recorded at the call
   (before, each pass's first draw went through the run path, which did this): a draw counts as GPU work for
   the next engine wait (it was dropped as redundant); a wait is deferred to the pass's end only when no
   earlier pass's target is still unordered (the engine binds the next targets, then waits, then samples the
   last ones); a draw marks the attachments it writes, so a snapshot of one is not reused.
   Checked: at every draw, the setters' state and the command buffer's bindings against the same state worked
   out again from the context, 5.2 million draws in Earth patrol, no difference. Earth patrol on lavapipe:
   8,362 draws a frame at the call (6,795 sampling targets), 263 through a run, 33 clears at the call. CPU per
   frame: the setters' bindings 47.4 ms, the draw calls' pipelines 2.6 and commands 3.0; main's `draw()` was
   28.4 ms in all, so recording costs more: setters bind state no draw reads. About 27% more render passes
   end (4,373 against 3,433 per statistics interval), and 250 frames in the world took 703 s against main's
   530 to 615 s (the pass-at-binding step alone: 765 s; runs vary by up to 45%).
   Since then (2026-12-22) both costs are gone. A target binding names the list's targets (`recording_targets`)
   and their render pass begins at the first draw or clear into them (`open_pass`): the engine often waits between
   the two, which ended the pass just begun and sent the draw through `recording_add` to begin it again. A
   setter still works its part of the state out at its call, into the context's draw, and marks it due
   (`recording_bind`); the next draw binds the pipeline, then what is due, once (`Renderer::emit`), constants
   only for the slots its shaders read. Checked: at every draw all of the state worked out and bound again,
   1.5 million draws in Earth patrol, no difference. Against main before it on the same machine (lavapipe, Earth
   patrol, 8,600 draws a frame): the setters' state 54 ms to 28 ms of CPU a frame, 3.4 bindings a draw to 1.0;
   draws through a run 259 to 140 a frame; passes per statistics interval 4,418 to 3,378 (main before passes began
   at bindings: 3,433). The frame rate did not change measurably: lavapipe's rendering takes nearly all of it.
   The gear textures `texture_build` composes differed from run to run (weapon panels dark, beige, or in bands),
   on main as well. Cause, fixed (P0086): the native texture of a page took its size from the fields a package's
   texture object has at +0x28..0x34, but the object of a texture the engine makes is only the 32-byte
   description; past it lies whatever the object there before left. A page of 2048x2048 on a reused tag was
   84x84, 45x45 or 1x1, so its mips were laid out and uploaded at the wrong size. The pages are now described
   where the engine makes them (`tag_texture_create`) and their native textures end where it frees the object
   (`tag_object_free`). An earlier note here blamed source textures whose memory was not settled (66 of 887
   changing between two reads); that was an error of the measurement, which read past the sources' ends.
   Compared with the packages' own bytes, 438 of 444 sources were the same; the other 6 have a height the
   comparison rounded differently and were not checked further.
   (Since P0092 the watch below only logs; `D1_NO_BLOCK_DETECT` is gone.) Runs on lavapipe needed `D1_NO_BLOCK_DETECT=1` (docs/findings-log.md): without it the engine's own watchdog
   (0092a3d0) stops the game when a job stalls for a slow frame ("hitch detected: ... render_submit_view job ...
   stalled", 38 s into the world in two runs with 2 s frames). It is not a renderer fault.
   Two Earth patrol runs stayed black after entering the world for as long as they were watched (718 and 993 s;
   others show it 180 to 550 s in). The log has the reason: the public activity's host was taken for crashed
   ("error_host_crashed") and the game began a repair transition, which blacks the screen. That is the online
   side (the backend and its timing on a slow machine); not looked into, and not seen on main in one run beside them.
   Then the draw record went (P0094): see "The draw record is gone" below.
3. **Render targets in the engine's region** (step 1). All render-target memory is one engine region
   (`0081a8f0`: `0x1C200000` bytes, fixed records, 20 surface slots and a LIFO heap; findings in "The
   renderer from here" below). The region becomes Vulkan memory and each record's image is placed at the
   engine's offset, scaled by the largest Vulkan-to-engine size ratio measured on the GPU at start-up
   (1.06x on the owner's Intel Arc, 1.58x on lavapipe), or given its own Vulkan size. The record fill
   (`00819f20` / `0081a330`, reconstructed with enhanced overrides, P0028) hands memory over, so it records the `UNDEFINED` transition
   there. The few deliberate reads through a different-format alias become explicit copies. The image a
   T# samples is the record's own (record `+0xB4`), not one found by address.
   Open question to settle here: a 20x45 target is bound at an address that is later sampled as 160x90
   (format 97) by a T# naming a record no pass renders to.
   Measured again (`D1_NG_LOG_TARGETS=1` logs each case): in Earth patrol this is the only sampled
   target whose record's image is not the one the surface lookup picks, and the only T# that matches
   no image at its address. At `0x565fc0000` there are four images: 160x90 RGBA16F (the record's,
   tile mode 14, pitch 256, never rendered), 160x90 RGBA8 (never rendered), and 40x45 and 20x45
   RGBA16F (pitch 128, both rendered; the 20x45 is the current one, which the fallback samples). Every
   other T# that names a record resolves to that record's own image. Settled with a trace of that
   address: each frame the engine fills and releases records there for a 160x90 RGBA8 target and
   the 40x45 and 20x45 RGBA16F targets of a downsample chain (each rendered, then sampled by the
   next pass). The 160x90 RGBA16F record was filled at load and released; its T# is still sampled
   every frame by one draw (made through `007da370`, 96 indices), which on the console reads the
   chain's bytes through the wrong size and pitch (B0016). Sampling every record-named target by its
   record's own image (this one then reads an image nothing rendered) leaves Earth patrol frames
   visibly unchanged. So record identity can replace the surface lookup; what remains for it is
   the same check in orbit and the Tower, and a defined (cleared) first content for record images.
   Record images already start cleared (color_target / depth_target clear a new target). Tried and
   measured (Earth patrol, not kept): making each record's image at the engine's fill (P0028) and
   resolving a sampled target from the slot's object pointer (record `+0xB4`) misses most targets, for
   three reasons the next steps have to cover first:
   - Records are changed after their fill without another fill: record 95's T# (640x360) is sampled
     with base `0x5666e000` and different words 1 and 3 than it had at its fill (base `0x56680000`), so
     something re-points records (their address `+0x40` and T#) after `00819f20` / `0081a330`.
   - T#-only records (no target flag `0x10000`: 116, 117, 118, 640x360 and 1x1) are sampled at
     addresses whose memory another record's target renders. (Corrected with P0089: there are no aliases here.
     The 20 fixed records, 1-20, get their T# before their target, `0081a980`; and the movie player's planes,
     `0033e600`, have no target because the CPU writes them.)
   - Engine objects outside the table hold target T#s too (heap objects at `0x404122060` /
     `0x4041220b0`: 512x512 R8 and 512x1 RGBA16F in the target region).
   So the source of a sampled target's identity is: the re-pointing function, the alias records and
   the T#-holding objects, each to be found and reconstructed before the surface lookup can go.
   Where to start (static analysis): the record table has more entry points than the four P0028
   covers. `008187e0` allocates (`0081be00`), fills the target unless the descriptor's flag `0x10` is
   set (a T#-only record), always fills the T#, and on a failed fill releases through a third path,
   `00818890` (`0081bfe0`), which P0028 does not see. `00818930` allocates through `0081b920` and
   fills both. The fill bits are the record's own (`0x10000` / `0x20000` are byte 2 bits 0 and 1,
   set at the end of each fill). Other writers of a T#'s base (`00f841b0` callers) are `007d3cb0`,
   `007d4480`, `007d61a0`, `007dc7b0`, `007e08a0`, `007e5990`, `0081d990` and `008b3440`: the
   re-pointing of records and the heap objects holding target T#s are among them.
   Settled with hardware watchpoints on record 95 in Earth patrol: nothing re-points a record behind
   the fills. Every change to its address (`+0x40`, written by the allocators `0081b920` and
   `0081b5e0`) is followed by the fills, and every write to its T# comes from the fills (P0028 sees
   them all, the third release included since 9b2c3bf). Record ids are reused within a frame: a
   record is filled, sampled, released and filled again for another target. The stale words came
   from resolving the sample later (at the list's run) than the draw that made it. So a sampled
   target's identity has to be taken at the draw call itself: the capture reads the slot's record
   and takes the image the record has at that moment (each record's image published at its fill,
   lock-free for the capture; none after its release, which is B0016's case). Still to settle
   before the surface lookup can go: T#-only records (no target of their own; they read memory a
   target record renders) and the heap objects holding target T#s (`0x404122060`).
   Done: each record's image is made at the engine's fill (`record_filled`, no queue) and published
   per record id; a draw's capture takes the image its slot's record has at the call
   (`Draw::tex_target`, lock-free), and resolution, feedback copies and the at-call path use it.
   A released record's T# (B0016) reads a blank view. Earth patrol per stats interval: about 5,400
   sampled-target views from the draw's record, 14 of released records, 8-10 still found by surface
   (the T#-only records and heap objects above); 7,517 draws per frame recorded at the call (5,756
   sampling targets), frames the same.
   Then settled what names a sampled target: the engine passes T#s on by value. Its users mostly bind
   copies (`0081c4b0` copies a record's T# into the table's T# copies at `+0x65CC`, reconstructed and
   tested; other copies live in heap structures and globals), so neither the slot's object nor the
   record id at the draw names it. The T# the fill made does: each fill publishes its T#'s words ->
   the image it was made for (`publish_desc`, a lock-free table read at the draw call), and a
   T#-only record (no target of its own) is tied to the target whose memory it reads at its own fill.
   The draw-time surface lookup, the shared-target cache and the queued record events are gone.
   Earth patrol: every sampled target (about 35,000 resolutions per stats interval) is named by the
   T# its record's fill made, none by surface; 7,481 draws per frame at the call (5,756 sampling
   targets); frames the same. A released record's T# (B0016) now reads that record's own image,
   which nothing rendered. `target_for` remains only where a T#-only record is filled.
   Bindings now go by record too. A record's fill files its image under the register words it made
   (record `+0x88` colour, `+0x54` depth, leaving out the view word). The engine binds a target by
   passing those words on, so `color_target` / `depth_target` take the record's image directly and
   no longer make images at a draw. The only other targets the engine binds are the video-out display
   buffers (`sceVideoOutRegisterBuffers`): each gets its image at its first binding, and present and
   the frame dumps show the display buffer the flip names. Any other binding is logged as a blocker
   and not rendered. Earth patrol (lavapipe, 45 minutes from launch): 0 blockers, about 4,400 record
   bindings and 40 display-buffer bindings per stats interval, frames correct.
   Deletes: `target_for` (target selection by surface), "current target at an address", rebind
   counters, the never-rendered image rule and base-target aliasing counts.
   Steps 2 and 3 land together: aliased placement needs the barriers at the engine's own points,
   which only recording at the call can provide (see "Steps 1 and 2 go together" below).
4. **The engine's sync calls become barriers** (step 4). These calls become barriers on the context's
   command buffer: `gpu_flush_wait` (`007e03a0`), `flush_render_targets` (`007df6e0`), the waits after
   clears, copies and dispatches, `decompress_target` (`007e2000`), `resolve_depth` (`007e08a0`) and
   `unbind_texture_everywhere` (`007e1510`). Their overrides are empty or device-state-only today
   (P0026), because the replay infers hazards instead.
   Census (Earth patrol, lavapipe, about 10 frames per stats interval in the world, 188 engine passes
   per frame). Per frame the engine makes about:
   - 220 `gpu_flush_wait` calls (an end-of-pipe label, a wait on it, and a cache flush: more than one
     per pass);
   - 8 `flush_render_targets` calls;
   - 1 `resolve_depth` call;
   - 418 `unbind_texture_everywhere` calls;
   - no `decompress_target` calls.
   The renderer meanwhile copied 11 feedback snapshots per frame (2 more reused). Over the whole run,
   5,219 frames including loading: 159,909 flush-waits, 2,876 target flushes, 857 depth resolves,
   317,030 unbinds, 5,662 snapshots.
   So the engine already marks every render-to-texture transition the console needs. The design:
   - Each flush-wait and target flush becomes a barrier in the context's own stream, covering the
     images written since the previous one.
   - A sampled attachment the draw does not write (the snapshot case) uses a read-only or
     feedback-loop layout instead of a copy.
   - The renderer's pass splitting by written/sampled sets goes.
   First part done (P0031): `gpu_flush_wait`, `flush_render_targets` and `resolve_depth` record a
   `Draw::Sync` in the context's stream, and the renderer makes it a barrier at that point. A pass
   instance's end no longer makes all earlier writes visible to shaders; it only orders attachment
   writes and load/store, and makes them visible to the renderer's own copies.
   Earth patrol (lavapipe): about 229 sync barriers per frame, and the same frame as before.
   Synchronisation validation (`D1_VK_VALIDATION=sync`, which reports a deliberate hazard in a
   standalone check) found no hazard up to and into the world. Under validation the process
   reaches about 6 GB and is killed for memory there.
   A control build without the sync barrier was clean too, so other full barriers still cover these
   hazards. They are:
   - one at the start of every command buffer (`begin_record`, about two per frame on a loading
     screen);
   - the query/predicate ones;
   - the upload ones.
   Removing those, so that the engine's sync points carry the ordering, is the next part.
   Second part (P0034): a sync point is a full barrier only where one is needed.
   - A sync point with no GPU work since the last full barrier records nothing. The engine often
     waits again on what it has just waited for.
   - A sync point inside a render pass, with only draws since the last full barrier, is ordered by
     that pass's end. Graphics shaders compile no memory stores, so the only writes to order are
     the pass's attachment writes. The pass end now makes those visible to every later read,
     including shader sampling. A draw of the same pass that samples its own attachment reads a
     snapshot.
   - Before, every sync point ended the pass, storing and reloading its attachments, and drained
     the GPU with an all-commands barrier.
   Owner's measurement before the change (test 70, RTX 5090, 2560x1440, standing still on Earth
   patrol): 61-75 fps. Queue present averaged 10.7-11.4 ms while the CPU recorded and submitted in
   under 2 ms, so the GPU was the limit. Earlier builds without the sync barriers held 120 fps in the
   same place.
   Earth patrol (lavapipe): of 2,290 sync points per stats interval, 1,880 are now ordered by their
   pass's end, 250 had no work since the last barrier, and 160 (7%) are full barriers. The in-world
   frame is the same as before. Real-GPU frame rate: pending the owner's measurement.
   Third part (P0035): each engine call orders what it names, from its own arguments.
   - `gpu_flush_wait` (the console's end-of-pipe wait and full cache flush) stays the whole-memory
     barrier above.
   - `flush_render_targets(set)` flushes each enabled target's range from the colour caches on the
     console. Natively each named target's image gets its own barrier, attachment write to shader
     read.
   - `resolve_depth(source, dest)` does the same for the source depth target.
   - A render pass's end no longer makes anything readable by shaders, and records no barrier of
     its own. Its attachments join the command buffer's list of unordered attachment writes
     (`att_written`); the next pass that attaches one of them, or a copy or upload that reads or
     writes one, orders that image first (`order_attachments`, one image barrier each). Passes that
     share no attachment are not ordered against each other and may overlap on the GPU (until test
     79 every pass end was a global attachment-to-attachment barrier: the GPU drained between
     every two passes). A command buffer starts with a full barrier, so the list is per command
     buffer. Shader reads of a target wait for the engine's flush of it, or for a `gpu_flush_wait`.
   - Where the flush lands: a target of the open pass becomes readable at that pass's end. One
     rendered by an earlier pass of the command buffer gets its barrier at once, and the open pass
     ends first (Vulkan has no barrier inside a render pass instance).
   - Check: each recording keeps the targets it has rendered since its last full barrier that no
     flush has covered. A draw that samples one of them, other than its own attachment (a snapshot),
     is logged as a blocker and counted ("draws sampling an unflushed target").
   - The recompiler rejects memory stores in shaders (recompile.cpp, emit_buffer_load), so draws
     write only their attachments. Both the in-pass handling above and this check rely on that.
   Earth patrol (lavapipe), in the world, per stats interval: 90 target flushes naming 130 targets.
   120 became readable at their own pass's end, 10 were readable already, none needed a pass split,
   none had no image. 0 draws sampled an unflushed target over the whole run. So the engine flushes
   each target right after drawing it, while its pass is still open: the console's own pattern.
   Lavapipe runs commands in order, so its frames cannot show a missing barrier. The counters above
   and synchronisation validation are the evidence for this part.
   Fourth part (P0036): attachments a draw only samples are read in place, without a copy.
   - Such an attachment is now read in place. The render pass instance stores it with
     `VK_ATTACHMENT_STORE_OP_NONE`, so nothing in the instance writes it and no store can race with
     the samples. This is the case the spec describes as sampling from a read-only attachment.
   - A run that does write the attachment ends that instance, as before (pass_live).
   - Still copied:
     - true feedback loops: a draw samples a colour target it also writes (GCN reads memory as it
       was before the pass);
     - a draw that samples the depth aspect while writing the stencil. Vulkan needs the sampled
       aspect in a read-only layout, which means separate depth and stencil layouts.
   - Earth patrol (lavapipe), per stats interval in the world: 970 runs sample an attachment in
     place. 60 copies remain: 50 true feedback loops (a 1920x1080 RGBA8 target sampled by a run
     writing MRT 0 and 1) and 10 depth-sampled, stencil-written. Before this change there were 110
     copies per interval (about 11 per frame); now 60. The in-world frame is unchanged.
   - Synchronisation validation: 0 hazards through loading and into the world.
   Fifth part: the two remaining copy cases read in place, the way a PC game does them.
   - Depth sampled while the stencil is written: the depth aspect's attachment is stored with
     `STORE_OP_NONE` and the stencil's as usual (dynamic rendering keeps them apart); the draws
     sample the depth aspect in place.
   - Decals sampling the G-buffer target they write, at their own pixel: Vulkan 1.4 local reads
     (input attachments in the pass, a framebuffer-local barrier before each such draw). The
     recompiler proves the read is at the fragment's own pixel; the renderer checks the
     constants it depends on at the draw (docs/native-renderer-design.md, "Local reads").
   - Earth patrol (lavapipe), per stats interval in the world: 450-480 decal draws read the
     G-buffer in place and about 330 runs sample depth while writing stencil, in place. Target
     copies went from about 150 to 30. The in-world frame matches the previous build's at the
     same frame (only the weapon's sway, the trees' wind and the clouds differ).
   - A list's end no longer takes the renderer lock for its own work: its pass end, upload
     barriers and `vkEndCommandBuffer` run on the engine's thread (the command buffer and its
     slot belong to the list); only the query predicates' shared slots, the statistics and the
     slot's state change under the lock. Measured over every in-world stats interval of Earth
     patrol (lavapipe), the steady state did not change: list ends took 3-5 ms per stats frame
     before and after, the lists' engine-thread time 63-90 ms and the wait for the lock 10-30 ms in
     both; the 100+ ms intervals are spikes both builds show (the figures first given for this
     change compared one such spike with a steady interval).
   - A run that only reads attachments in place (and depth beside a written stencil) decides that
     without the lock; only a local-read check or a copy takes it. Runs whose feedback check took
     the lock: 28% -> 5%.
   Deletes: hazard inference and feedback snapshots.

5. **The rest of the address path.** Textures the CPU writes (the dynamic-texture slots, tracked today by
   address ranges and generations) get native ownership, made at the engine call that creates them.
   The texture lease registry (`native/gfx/native_texture_leases.h`), which now only stops a draw
   copying a descriptor the engine is rewriting, goes with capture in item 2.
   Deletes: range generations and the lease registry (gone, P0094: `ng::resource_gate`).
   Done: the readback of small never-sampled targets is gone. It copied six of them into guest
   memory after every submission: 80x45 R8, 32x32 RGBA8, 1x1 RGBA32F and three 40x1 targets.
   Access watchpoints were set on the first dword of each, and on a second dword of the 1x1 and the
   32x32, over two Earth patrol runs of about 23 and 11 minutes. No game code touched any of them.
   The 5,800 hits all came from one site, the renderer's own tiling copy that wrote the readback.
   Removed with it: `queue_readbacks`, the readback buffers (never freed before), the
   sampled/T#/target-count address sets that only fed it, and the F7 toggle. A 22-minute run without
   it renders the patrol at the same brightness as before (78.6 against 81.3).
6. **Remaining console-library replacements.** d1-native still replaces some Sony graphics-library
   entry points directly instead of overriding the engine function that calls them:
   - constant bindings: `00f8b500`, as `s_set_cbs`;
   - V#/C# builders: `00f7cf90`, `00f7d180`, `00f7d010`;
   - texture construction: `00f83530`, `00f83ab0`, `00f89bd0`;
   - surface tiling: `00f8a330`.
   Each engine caller gets a faithful source and replay test, then an override that works with native
   objects, and the replacement is deleted.
   Done (P0038, P0039): the device layer no longer reaches the console library's context functions.
   Every engine caller of the constant binding (`00f8b500`), the V#/C# builders (`00f7cf90`,
   `00f7d180`, `00f7d010`), constant memory (`00f7feb0`), the end-of-pipe label and interrupt
   (`00f80c90`, `00f80d70`), the occlusion counters (`00f80ae0`), predication (`00f809f0`,
   `00f80a80`) and DMA (`00f8f3a0`) is overridden and calls the native device (`native_bind_constants`,
   `native_alloc_constants_raw`, `native_occlusion_counters`, `native_predicate_begin` / `_end`,
   `native_end_of_pipe_interrupt`; the blitter and command-buffer manager replacements call the native
   label and copy directly). The four callers that had no override yet got faithful sources, replay tests
   and overrides: `bind_vs_constant_block` (`007e2b50`), `predicate_begin` (`007e14b0`), `predicate_end`
   (`007e14d0`) and `cmdlist_end_and_submit` (`007dce80`). The library entries themselves are no longer
   native implementations: each is a logged blocker (`nd: BLOCKER: the console library's ...`), never
   reached from boot into Earth patrol. Constant buffers are bound by address and size; no V# is built
   for them. Still replaced at the library: texture construction and surface tiling (above), whose
   callers (ten engine functions, most outside the device layer) build the T#s the engine keeps.
   Flip and video out (`native_gfx_flip`, the event queues in
   `native/src/presenter.cpp`) go when the frame loop's present path (`present_prepare` `007e5590` is
   already overridden) presents directly.
   Progress (P0040): the per-frame half of that path is native. `wait_for_flip` (`007e5450`) and
   `frame_submit_done` (`007e56c0`) have faithful sources, replay tests and overrides. The flip wait
   blocks on the presenter's own display events (`native_wait_display_event`: a finished submission or
   a shown frame, each consumed once in order, as the console queue's end-of-pipe and flip events
   were) and, while 3 or more flips are queued, on the next flip (`native_wait_next_flip`) instead of
   sleeping a microsecond and polling the video-out status. The frame end drops the driver's
   submit-done and the splash-screen call.
   Progress (P0041): the shutdown (`gfx_shutdown`, `007e5330`) waits on the presenter until every frame
   submitted for flipping is shown (`native_wait_flips_done`) and closes no video-out port. The GPU
   exception watchdog (`gpu_watchdog_start`, `008061a0`) is not started: on the console it polls a
   kernel event queue for the driver's GPU exception events every 500 ms; natively nothing raises
   them, and the renderer reports a lost or failed GPU where its Vulkan calls fail. Both have faithful
   sources and replay tests.
   Done (P0042): the device setup (`gfx_device_init`, `007e40a0`, 3,885 bytes) has a faithful source and
   replay test (`tests/replay/verify_gfx_init.py`) and an override that uses the presenter as the
   display: no video-out port, no flip queue, the display buffers registered with the presenter
   (`native_display_register_buffers`), and the display size taken from the render resolution setting
   (the byte patch of its 1920x1080 immediates in `hooks.cpp` is gone). No engine function reaches the
   console's video-out or kernel event-queue entry points any more.
   Done: their emulation is deleted. A census of every system function the game calls from boot into
   Earth patrol found three graphics ones still called: `sceGnmIsUserPaEnabled`,
   `sceVideoOutColorSettingsSetGamma_` and `sceVideoOutAdjustColor_` (at start; the presenter applies
   no gamma ramp, so both answer success). The census named functions by their entry, and the two
   colour calls shared one; the first run with the blockers stopped at `sceVideoOutAdjustColor_`,
   which is how that was found. The rest
   (video-out open, buffers, flip and vblank events, flip status and labels, resolution status, flip
   submission, the Gnm end-of-pipe event, submit-done, default hardware state, shader setters, the
   GPU exception event) are each a logged BLOCKER that stops the game if reached, with the vblank
   thread, the event-queue triggers and the flip labels gone. The presenter keeps only what it uses:
   the display buffers the engine registered, the flip status `native_flip_completion` reports, and
   the display events the engine's flip wait blocks on. The kernel event queue stays as a platform
   service for user events.
   Measured, not covered by the census: the render-target placement the next step needs. Every target
   record is in the engine's target region, but for about 11% of fills Vulkan needs more memory than
   the engine's allocation (up to 4x on lavapipe: combined depth-stencil images, which the console
   keeps as separate depth and stencil surfaces, and a 32x32 RGBA8 target padded to 128 KiB), so the
   images cannot simply be placed at the engine's offsets in one allocation yet.
7. **Measure on real GPUs.** Every item above needs the acceptance runs: Windows and Linux builds, orbit,
   Earth patrol and the Tower against the baseline frames, and renderer CPU per frame, GPU time, frame
   pacing and memory. Headless runs use lavapipe (about 0.8 fps), so frame pacing and GPU cost can only
   be judged on the owner's machines. The latest package for that is test-61 (P0026); its result has
   not come back yet.

Not in this list: shaders (piece 3). All of them are converted from GCN to SPIR-V at the first start, before
the game runs (`native/gfx/backend/shader_library.cpp`), and stored; none during play. Piece 4 (the world drawn between ticks,
the camera every frame) is frame-scheduler work, tracked in step 4 of "Next steps".

## Order

| # | Piece | Boundary to replace | Replaces |
|---|---|---|---|
| 1 | **GPU resources** | The engine's 15 graphics resource callbacks (table at `0254ee30`, installed by `007d3400`): bind, release, re-point, move copy/commit, set resident mips, resource builder | Address-based texture and buffer tracking: hashing T# descriptors, epochs, leases, write watching, detiling on the draw path |
| 2 | **Draw interface** | The engine's device-context API (`007dc180`-`007e5590`): render targets, viewport, blend/depth/stencil presets, set VS/PS, set texture/sampler, vertex streams, index buffer, constant buffers, draw, clear, copy, dispatch, command list begin/end/submit | Decoding PS4 command buffers (PM4) and GPU registers |
| 3 | **Shaders** | Shader resources (resource types 8/9/12/13) | Done: no shader is translated while the game runs; all are converted before it starts and stored |
| 4 | **Frame scheduler** | Main loop `00594460`, stage graphs `00593970`, tick accumulator `00591710`/`00591d40`, job workers | Frame pacing built around a console's fixed 30 Hz flip; native threads and waits |
| 5 | **Platform** | File I/O, memory, threads, time, input, audio | The PS4 system-library layer (partly done: libc, FIOS, allocator) |
| 6 | **Game code** | Outward from the engine: simulation, UI, networking | The rest of the executable |

Pieces 1-3 together are the renderer. They come first because they are where the frame time and the
visible faults are.

### The renderer from here (decided after a wrong turn)

Pieces 1 and 2 were built as a capture layer: the engine's device-context calls run unchanged, write
console-format state into the context, and d1-native captures each draw into a draw record that the
renderer replays into Vulkan. Much of the recent work (lock reductions, shared and per-thread lookup
caches, per-address rebind counters, target selection by surface, feedback-snapshot caching, pass tags
on draw records) optimised that layer instead of replacing it. That is not the goal (AGENTS.md: replace,
never optimise the translation). The order now:

1. **Render-target pools as Vulkan memory.** The engine places targets at offsets in its own pools
   (`0081be00`: record `+0x40` offset, `+0x50` pool) and reuses the memory within a frame on purpose.
   Each pool becomes a Vulkan memory allocation and each record's image is bound at the engine's own
   offset (aliased), so reading through another alias is the same memory, as on the console; format
   changes between aliases that Vulkan does not define become planned copies. Deletes: target selection
   by surface (`target_for`), "current target at an address", rebind counters, the never-rendered image
   rule, base_targets aliasing counts.
2. **A native device layer.** Each engine device context (the main one, the four workers) is a Vulkan
   recorder; the device-context functions (`007dc180`-`007e5590`) are replaced one by one with native
   versions that record directly: set targets (render pass), presets (render states, done), set VS/PS,
   textures, samplers, vertex streams, index buffer, constants, draw, clear, copy, dispatch. The engine's
   synchronisation calls (`gpu_flush_wait` `007e03a0`, waits after clears/copies/dispatch,
   `decompress_target` `007e2000`, `resolve_depth` `007e08a0`, `unbind_texture_everywhere` `007e1510`)
   become the barriers. Command-list begin/inherit/end/submit (`007dcce0`, `007dd6a0`, `007dcec0`,
   `007dd060`) become command buffers and `vkQueueSubmit` in the engine's order. Each function is
   reconstructed faithfully in `src/` and the native version is its override. Deletes: draw capture and
   draw records, record_list and its replay, pre-pass, per-draw resource lookups,
   hazard inference, the renderer lock on the draw path, pass tags, the per-thread and shared lookup
   caches.
3. **Ahead-of-time shaders** with pipeline libraries (done: every shader in the packages is compiled
   on first launch, pipelines are fast-linked from per-shader libraries; docs/native-renderer-design.md).

**Steps 1 and 2 go together.** Placing targets at the engine's offsets in one Vulkan allocation means
images of different formats share memory. Vulkan allows it, but when a different image takes over the
memory it must be told at that point in the GPU's work (an `UNDEFINED` transition: on GPUs that keep
compression metadata, such as the user's Intel Arc, skipping it corrupts the surface). The engine states
those points itself (a record fill hands out the memory; its flush, wait and decompress calls order the
work), but the replay records lists after the fact and cannot place a barrier at them; doing it there
would mean guessing. So the order is: the context's command buffer (2.2 below), set targets and draw at
the call (2.3) with targets placed in the region (step 1) and the record fill as the handover, then the
engine's synchronisation calls as barriers (2.4). Measured for step 1: Vulkan needs at most 1.06x the
engine's bytes for a target on the user's Arc (Earth patrol, test-58), 1.58x on lavapipe.

Step 1 findings: the eight record pools at table `+0x6538` (`0081cad0`, used only by `008187e0`,
itself called from one place) are empty in play. All render-target memory is one engine region made by
`0081a8f0`: `0x1C200000` bytes of GPU class `0xE` (`000b4a60`), base at table `+0x155D0`, plus a small
`0x64000` region at `+0x155E8`. Inside it: fixed records made at start-up (`0081a980`, ids 1-0x15, from
the descriptors at `02707c38`), 20 surface slots at `+0x5428` (`0xB8` each, best-fit splits: `0081c130`
finds, `0081b920` places, `0081cba0` / `0081cc40` acquire and release) and a LIFO heap (base `+0x65B8`,
cursor `+0x65C0`, limit `+0x65C4`; `0081b5e0` pushes, release `0081b830` pops) used by
`00818490`, the common path with 16 callers. Measured in Earth patrol: every record fill is inside the
region (3,540 per interval, 0 outside); on lavapipe, Vulkan needs more memory than the engine's bytes for
11% of them, up to 1.58x, so images cannot sit at the engine's offsets byte for byte: offsets are scaled
(one block of region x the largest ratio, measured per GPU at start-up) or each placement gets its Vulkan
size. Which image a T# reads is answered by the record itself (the sampling T# is copied from record
`+0xB4`), not by memory placement: that replaces target selection by surface; reading through a
different-format alias is undefined in Vulkan, so the few deliberate cases become explicit copies.

Measured with the record T#s registered: every render target sampled in Earth patrol is named by a
record's own T#, and in every case so far the surface lookup (`target_for`) picked a different image:
the T# names a 160x90 (format 97) record and a 34x34 (format 37) record that no pass ever rendered to,
and the lookup fell back to another target at the same address (20x45, 80x45). The 160x90 target is
written by a compute dispatch (5x5 groups), and compute dispatches are not executed at all: the device
layer's `dispatch` (`007e0780`) still runs the original, whose console commands go nowhere since the
command-buffer path was removed (4 dispatches in a whole Earth patrol run, at load). So the first piece
of the native device layer is dispatch: compute shaders recorded on the engine's context, writing the
record's own image.

Native device layer, first function: both of the engine's dispatch callers are utilities, not
general compute: `compute_copy` (`007e05c0`, copy a region of one render target into another,
used by `00818ae0` to copy a bound record into another) and `clear_by_compute` (`007e1d10`, CMASK /
HTILE / fast-clear metadata, which Vulkan does not have). `compute_copy` is now replaced by a native
target copy recorded in order on the engine's context (a blit between the two targets' own images,
nearest sampling, or an image copy where the device cannot blit the format): 25 copies in an Earth
patrol run and 32 in orbit that never executed before. The 160x90 target is not one of them: the
engine binds a 20x45 target at that address and samples it as 160x90, so how it is written is still
open.

What recording at the call needs (the contracts in the way, in the order they get replaced):

1. **Constants.** The engine sets constant buffers through Sony's constant update engine (CUE, the
   `00f8b...` library calls hooked as `s_set_cbs` and friends). Some draws read constants that live in
   the console's constant-engine RAM, whose final contents are known only when the list is submitted
   (`LateCb`, filled by `fill_late` at submission from the constant-engine state carried across lists
   in submission order). A draw cannot be recorded at its call while its constants are only decided
   at submission. Native: the CUE calls write native upload memory at the call, the shader reads its
   constants from there, and the constant-engine state and late filling are deleted.
   Measured in Earth patrol: about 4,400 late constant buffers in a run (about 3 a frame), and 96% of
   them differ from the binding the draw's own context had when the draw was made. So the engine does
   rely on constant bindings carried across lists in submission order (set in one list, read by a
   draw in another); the native version has to reproduce where they come from (most likely the
   main context's bindings at the moment a worker list inherits its state) before late filling can go.
   All of them are one binding: vertex and pixel constant slot 13 (the slot comes from the shader's
   metadata, `+0x90` VS / `+0x120` PS), 64 bytes, read by worker lists. It is a render view's screen
   constants, written by `0081fb90` (and the similar `00820330` / `00820480`) from the view's
   parameters at `+0x1010` and bound once per view on the context that sets the view up. The binding
   in effect when the worker list began matches the submission-order value 47% of the time, and the
   draw's own context's binding 4%: several views are set up one after another before their worker
   lists run, so neither "now" nor "at begin" is the view's binding. Native: the view's constant block
   belongs to the render view; a worker list that inherits a view's snapshot (`+0xC18`) binds that
   view's block. The snapshot is saved by `007db900` (out, main context, kind) as the main
context's list ends (`00811ab0`), into the view's block at `+0xC18`. Measured: 97% of late constants
are in lists inheriting a saved snapshot, and 97% of those equal the constant binding the saving
context had at that moment. So the saving context's constant bindings now belong to the snapshot
(hook on `007db900`), and a worker list starts with them bound: late constants went from about
4,500 to under 500 in an Earth patrol run. The rest (lists that inherit nothing, and the 3% that
differ) are still decided at submission. Those were all lists that inherit nothing, reading a
binding made on the same device context in an earlier list (the device context alternates between
two GfxContexts, and the console keeps constant bindings in constant-engine RAM across them): every
one matched the device context's own last binding. So each list now starts with its context's
bindings, and an inheriting list with its view snapshot's on top. Late constants: 0. The late
machinery (LateCb, fill_late, per-list late ring slots, the submission-order constant-engine
state) is deleted.

   **Constant memory (done).** Recording at the draw call needs the constants' final contents, and
   they aren't final at the call: in Earth patrol 2,133,815 of 7,650,091 constant buffers (about 28%)
   were written after their draw call and before the list closed (dynamic geometry: 0 of 170,391).
   On the console that's fine because the GPU reads the constant memory directly. Every bound
   constant buffer is in the command-buffer arena the device contexts allocate from (`s_alloc`; the first
   million checked, none elsewhere), and peak use is 36 MiB (256 MiB reserved at `0xF80000000`).
   The GPU reads that memory in place, as on the console: the renderer imports the arena into Vulkan
   (`VK_EXT_external_memory_host`, now required: without it the renderer logs a BLOCKER and the arena
   is refused) as one uniform buffer, and each constant buffer a draw binds is that buffer at the
   engine's own offset. Nothing is copied and nothing is filled at submission. `ctx_alloc` aligns every
   allocation to the GPU's `minUniformBufferOffsetAlignment` (at least 16), so every binding is legal; a
   misaligned one would be a BLOCKER and its draw skipped (measured 0). `D1_NG_CB_ALIGN=256` forces a
   larger alignment to check, on a GPU with a small one, the alignment a GPU such as the RTX 5090 asks
   for (Earth patrol on lavapipe with 256: every binding 256-byte aligned, 0 skipped, character select
   and orbit render as before). This replaces the ring copy (about 1 MiB in 9,000 buffers per frame in
   Earth patrol, copied by the CPU before each submit). On a discrete GPU the imported arena is system
   memory, so constant reads cross PCIe (cached in the GPU's L2) instead of the CPU copying them across
   first; the RTX 5090 timing run decides whether that costs GPU time. If it does, the native answer is
   the arena in device-local, CPU-visible memory (Resizable BAR) below 1 TiB, not the copy back.
   Arena chunks are reused once every recording made before their list was released has completed on
   the GPU (a recording-serial floor published by the renderer), instead of after three flips. A chunk that holds a binding
   still bound to a context or a view snapshot waits until it isn't.
2. **The context's command buffer.** Faithful sources first (src/evil/shared/engine/source/engine/gfx/
   device_context.cpp, tests/replay/verify_device_context.py): `cmdlist_begin` (`007dcce0`),
   `cmdlist_end` (`007dcec0`), `device_submit_queued` (`007dd060`), `cmdlist_begin_inherit`
   (`007dd6a0`: restores a render view's saved state, viewport and guard-band float maths included),
   `cmdlist_end_worker` (`007de950`) and `cmdlist_reserve` (`007dea90`) match the original (5,000 cases
   each, every path; quirks B0010-B0012). Their enhanced overrides (P0023, enhanced/evil/shared/engine/
   source/engine/gfx/device_context.cpp) attach each context's native list to the engine's
   command-list record and submit through the engine's own ring; the native record FIFO, the
   begin/close/drain hooks and the Gnm submit adapter are deleted. Orbit and Earth patrol render as
   before (lavapipe). The three target-binding calls (step 3's entry points) have faithful sources
   too (`set_render_targets`, `bind_single_rt`, `restore_viewport_and_targets`, 5,000 replay cases
   each) and are enhanced overrides that start the list's new pass (P0024). The six draws
   (`draw_indexed` `007e15d0`, `draw_indexed_instanced` `007e16a0`, `draw_instanced` `007e1710`,
   `draw` `007e17c0`, `draw_quads` `007e1840`, `draw_inline` `007e1960`) have faithful sources too
   (5,000 replay cases). Next: the list becomes a Vulkan command buffer recorded at the call (step 3).
   The plan for them: `cmdlist_begin` (`007dcce0`) and `cmdlist_begin_inherit`
   (`007dd6a0`) start a Vulkan command buffer for the context (an inheriting worker list starts in the
   render view's snapshot state); `cmdlist_end` (`007dcec0`) ends it and queues it; `device_submit_queued`
   (`007dd060`) submits in the engine's order. The main context is used by four threads in turn (the
   engine serialises them), so the command buffer belongs to the context, not to a thread.
3. **Set targets and draw.** `set_render_targets` (`007dfd10`), `bind_single_rt`, `restore_viewport_and_targets`
   begin dynamic rendering with the targets' own images; the setters (shaders, textures, samplers,
   streams, index buffer, presets) update the context's native state; `draw` records `vkCmdDraw*` with
   the pipeline and descriptors resolved from that state. The draw capture, draw records,
   `record_list`, pre-pass, resolve and the renderer lock on the draw path are then deleted.
   How step 3 goes, call by call (each function faithful in src/ with a replay test first, then its
   enhanced override; the console context's Gnm calls the override no longer makes are what the
   faithful code shows):
   - The context's native state, kept on the context (not on a draw): shaders (`set_vs` `7de800`,
     `set_ps` `7de7b0`), vertex layout and streams (`7deb70`, `7dec20`), index buffer (`7dee30`),
     textures and samplers (`7def20`, `7de8c0`, `7df310`, `7df250`, `7e1110`, `7df420`..`7df5c0`),
     constant buffers (`alloc_constant_buffer` `7df630`), presets (`7de4a0`, `7de590`, `7de640`),
     stencil (`7e0f70`, `7e0f90`, `7e0de0`), depth bounds (`7de710`), primitive setup (`7de860`),
     index reset (`7e2a80`). Each setter's override updates that state; the engine objects it is
     handed (shader wrappers, texture and buffer tags) are what the native tables already own.
   - Targets: the binding calls (done, P0024) resolve the context's target images once, at the call.
   - Draws (faithful: done): the override takes the pipeline and descriptors from the context's state
     and records the draw into the context's Vulkan command buffer, inside dynamic rendering on its
     targets. `clear` (`7e2a00`), `dispatch` (`7e0780`), `compute_copy` (`7e05c0`) and
     `draw_fullscreen` (`7e2cb0`) the same way.
   - The command buffer is begun by `cmdlist_begin` / `cmdlist_begin_inherit` (P0023: the list
     already starts there) and ended by `cmdlist_end`; `device_submit_queued` submits it.
   Progress measure: the Gnm calls d1-native turns into no-ops (59 in native_gfx.cpp's `kNoops`)
   can all go once every engine function that calls them has an override. Every one of those engine
   callers now has faithful source with a replay test (tests/replay/verify_device_context.py, 5,000
   cases per section): the device layer, draws, setters, the built-in passes (clears, copies,
   resolves, decompress, compute fill and copy, occlusion queries, flush and wait) and the frame
   begin and present. The overrides are in (P0025, P0026): none of those engine functions calls Gnm
   any more, and the no-op table is deleted. device_frame_reset no longer calls Gnmx's context
   reset (`00f8ede0`) either (item 1 of "Renderer: remaining work").
   Deleted at the end: `capture`, `ng::Draw` records, `record_list`, `pre_pass`, `target_for`,
   the renderer lock on the draw path and the Gnm no-op table for the calls the overrides replace.
4. **Synchronisation.** `gpu_flush_wait` (`007e03a0`), the waits after clears, copies and dispatches,
   `decompress_target` (`007e2000`), `resolve_depth` (`007e08a0`) and `unbind_texture_everywhere`
   (`007e1510`) become barriers; hazard inference and feedback snapshots are deleted.

Already native and kept: textures and buffers owned by engine objects, render states, target images made
at record fill, per-thread recording infrastructure, submission grouping.

## Piece 1: GPU resources

Every GPU asset the engine loads (textures, vertex and index buffers, shaders) is announced through the
callback table, by an engine handle. The native design:

- **One native object per engine handle.** `bind` creates it: a `VkImage` with the texture's full mip chain,
  or a `VkBuffer`. `release` destroys it once the GPU has finished with it. The handle is the identity; a
  memory address never is.
- **Contents are converted once**, when the engine says they are ready, on a loader thread: detile, upload,
  done. Nothing is re-hashed or re-checked per frame.
- **Streaming is explicit.** `set resident mips (handle, low, high)` is the engine telling the renderer that
  the sharp top mip arrived (`high`) or was dropped (`low` only). The native image keeps all mips; the call
  uploads the new top mip or moves the view's lowest mip. Nothing is recreated.
- **Moves are explicit.** `move copy` / `move commit` / `re-point` change where the engine keeps the source
  bytes. They do not change the native object.
- **Draws bind by handle.** The texture argument the engine passes to `set texture` is the texture tag's own
  data, so it maps to its handle and native object directly.

### Observed streaming behaviour

Traced with every call to `007d4480` logged (handle, low, high), Earth patrol, standing still:

- Sharp mips arrive as `(handle, 0, high)`: the high allocation holds the whole chain.
- They are dropped as `(handle, high + size of mip 0, 0)`: the low mips are the same allocation, past mip 0.
- 48 textures that received their sharp mip were dropped back together about 30 frames later, at the
  switch from the spawn's third-person camera to first person. Over the next 300 frames (lavapipe) none of
  them, or any other texture, flipped again: the engine's streaming decisions were stable.
- The requests come from CPU jobs that measure visible objects against the camera
  (`0052f780` "extract sobject hi mips", `0052fbb0` / `0052fc50` static and dynamic geometry), not from GPU
  feedback.

The renderer, not the engine, is failing to keep these textures stable. In the same run it rejected about
1,380 texture binds per report interval: full-resolution textures bound at load time (for example
1024x4096, 2048x2048) whose source size it could not establish from addresses, so the draw got a
placeholder instead. A texture that resolves on some frames and not others alternates on screen. Owning
the texture by handle from `bind` removes that inference.

### Status: textures and buffers done, shaders not yet

`Renderer::native_texture_*` in `native/gfx/renderer/textures.cpp` owns every engine texture (resource types
1-3). The engine's bind and resident-mips events (`resource_bind` and `h_mips` in
`native/src/native_gfx.cpp`) copy the bytes the new descriptor describes; a loader thread detiles them and
uploads them into the texture's one image; draws bind by the engine object they captured. Removed with it:
copying every captured texture's source bytes at draw capture, and the address-keyed prefetch and
resident-mips paths.

Measured, Earth patrol on lavapipe, against main `259df30`:

| | before | after |
|---|---|---|
| Texture binds failed per report interval | about 1,380 | 0 |
| Registered textures drawn but not owned natively | | 0 |
| Pre-pass CPU per frame | 75.8 ms | 13.6 ms |
| Renderer CPU per frame (all parts) | 101.7 ms | 35.7 ms |
| Images | 7,509 created, 802 dropped | about 3,400 live, none recreated in play |

The player's arms, weapon and the snow, black on main, are textured again.

`Renderer::native_buffer_*` owns every engine vertex and index buffer (resource types 4 and 6) the
same way: the bind event copies the bytes the engine hands over, the loader uploads them into the
object's own device-local allocation, and draws bind the allocation of the object they captured.
Moves and re-points keep it, because they never change the bytes: traced in Earth patrol, about
20,000 buffer moves, every one with identical contents. A new resource bound into an object (a new
object id in its identity) gets a new allocation; a sweep frees the allocations of objects whose
resource is gone. Index buffers also keep their bytes on the CPU for the few primitive types whose
indices are read there. Removed with it: the per-epoch geometry cache for engine buffers, the
geometry source snapshots and their leases, the loader's buffer re-preparation on every move, and
the per-draw geometry pinning at capture.

Measured, against main `ccae578`, lavapipe:

| | before | after |
|---|---|---|
| Buffer re-preparations caused by moves | about 20,000 per Earth patrol run | 0 (every move kept) |
| Draws dropped for missing geometry | none on main; about 460 per report interval on an Intel Arc once lists were recorded on engine threads (test-38) | 0 in Earth patrol and orbit |
| Engine buffers in Earth patrol | | 4,729, all owned and uploaded, none uploaded at first use in play |

The first-use case still exists: a draw whose buffer the loader has not reached yet uploads it into
the submission it is in, ahead of its draws.

Index memory that was no engine resource (about 90 index draws per frame in Earth patrol, 14 at the
character screen, each copied from the game's memory and write-tracked) had two sources, both now native
at the engine's own functions (P0044):

- Index buffers the engine's code creates from data it holds (a cube, a few quads, a strip pattern; 19
  in an Earth patrol run) go through one function, `index_buffer_create` (`007d4150`, faithful source in
  src/evil/shared/engine/source/engine/gfx/index_buffer.cpp, tests/replay/verify_index_buffer.py). Its
  enhanced override registers the finished buffer as a type-6 resource, so the renderer gives it its own
  allocation filled once, like any resource's index buffer. The engine never writes them again: the lock
  that is its only way to (`index_buffer_lock`, `007d2800`) is called only from that function, and hashing
  each one at every bind in Earth patrol (8,192 checks) found 0 changes.
- `draw_quads` (`007e1840`) draws through the engine's shared index list, which `gfx_device_init` fills
  with the identity. A draw of indices [first, first + count) through it is a draw of those vertices, so
  it is recorded as one (`Draw::first_vertex`, `vkCmdDraw` from that vertex) with no index buffer at all.
  A draw reaching the list's last entry (0xFFFF, the restart index it sets) would be a BLOCKER (none).

Index draws outside engine resources: 0 at the character screen and in Earth patrol.

Vertex buffers the engine's code creates (34 in an Earth patrol run: a cube, debug, UI, particle and
trail geometry) go through `vertex_buffer_create` (`007d3fc0`), and the engine changes one only
through its lock, ending the write with `vertex_buffer_unlock` (`007d6510`); faithful sources in
src/evil/shared/engine/source/engine/gfx/vertex_buffer.cpp, tests/replay/verify_vertex_buffer.py.
Their enhanced overrides (P0045) register the created buffer as a type-4 resource. Earth patrol: hashing
every one at every bind (131,072 checks) found 0 changes outside a lock. A first measurement had missed
these: the counter for vertex streams outside engine resources was never incremented, and deleting the
copy path below showed them (56,478 draws skipped in one run).

### Engine-written vertex buffers

The engine writes a vertex buffer only through its lock, and only the kind it creates for it (kind 1,
`vertex_buffer_create` through `007d4100`). Every such buffer is made in twos or threes (speedtree and
decorator chunks, particles, trails, debug lines: `007f0000`, `00830000`, `00850000`, `00870000`,
`008a0000`, `01060000`) and its writer cycles through them, one lock a frame each, as an engine does with
buffers the GPU reads in place. Each of the seven callers of `vertex_buffer_lock` (`007d64b0`) then
writes what it draws from the start: a full `memcpy`, or appends from a cursor it resets at the lock
(`008490d0`, `008a97b0`). None reads back or relies on what a buffer held before the lock.

P0045 copied the buffer at each unlock into a new device-local allocation: the whole buffer (up to
960,000 bytes) to a CPU copy, a staging buffer and a GPU copy, about 145 of them and 48 MiB per stats
interval in Earth patrol. P0048 does what a PC game's dynamic vertex buffer does instead. A kind-1
buffer's memory comes from the renderer at its creation (`vertex_buffer_memory`, `007e5750`, the
engine-heap allocation it replaces): host-visible geometry blocks, device-local too where the GPU
offers it, mapped for good. The engine writes its vertices straight into them and the GPU reads them
there. Each lock that starts a write (`vertex_buffer_lock`) hands the buffer new memory and the old
allocation retires once the GPU is done with it, as a driver renames a buffer mapped for a discarding
write, so a frame the GPU has not drawn yet keeps what it was recorded with whatever the engine's own
buffer count and the frames in flight. The unlock is the original's again; nothing copies or uploads.
Faithful sources for both in src/evil/shared/engine/source/engine/gfx/vertex_buffer.cpp
(tests/replay/verify_vertex_buffer.py). A kind-1 buffer created before the renderer exists, or that gets
no memory from it (a logged BLOCKER), keeps the engine heap's memory and is uploaded once, like kind 0.

Measured in Earth patrol (lavapipe, runs to in_world): before, 145-155 buffer copies per stats
interval (48-51 MiB, 30-43 ms of loader time); now 0, with 140-151 locks per interval each handed new
memory and none refused. With `D1_NG_CHECK_LIFETIME=1` (which now reports its count in the
statistics) 5,288,209 geometry bindings were checked: none read memory already freed or freed while
a draw could still read it. 0 draws skipped; the world frames are correct (the speedtree chunks, the
HUD). Not measured yet: a discrete GPU, where these reads cross PCIe unless the memory is device-local
and mapped (resizable BAR), as a PC game's dynamic buffers do.

With that, every vertex and index a draw reads comes from an engine buffer's native allocation
or the draw's own inline data (draw_inline). Measured 0 draws with geometry anywhere else at the
character screen and in Earth patrol, so the path that served it is deleted: the
address-keyed geometry cache (`GeoEntry`, `geo_get`, its 64 shards and eviction), the per-draw
copies of vertex and index memory that is no engine resource, their second copy at submission
(`Sub::recopy`, `D1_NG_RECOPY`) and the late-write check that compared them (`D1_NG_VERIFY_LATE`).
A draw whose vertices or indices are in memory that is no engine resource is now a BLOCKER: it is
logged with its caller and skipped ("geometry outside the engine's buffers" in the statistics).

CPU-written textures: the engine writes them in two places, and both now update the texture's GPU
image at the write. The glyph cache's upload (P0043) and the dynamic textures of the render-target
table, which the CPU writes between `dynamic_texture_lock` and `dynamic_texture_unlock` (`00818fa0`,
faithful source in src/evil/shared/engine/source/engine/gfx/dynamic_texture.cpp,
tests/replay/verify_dynamic_texture.py). Its enhanced override (P0046, P0089) hands the
rows and pitch the lock gave its caller to the image of the record's fill (`native_render_target_written`), in
place of the old hook that announced the write as an address range; no T#, no detiling, no memory snapshot.
A lock says whether its caller writes (`dynamic_texture_lock`'s second argument, which the console ignores). A
caller that only reads leaves the image alone: until P0089 its unlock copied the CPU's stale memory over it. At the character screen four records are written about
three times a frame; 0 writes are announced as ranges any more and 0 textures are copied at a draw.

With every CPU write the renderer must know of now reported by the engine function that makes it,
the page write-protection tracking is deleted: the `wt` tracker (protected pages, versions, fault
handler, the unmap and map notifications from the kernel layer), the fault census
(`D1_NG_LOG_FAULTS`, `D1_NG_CENSUS`) and the `D1_NG_DYNAMIC_COPY=0` switch that turned it back on.
A write to game memory no longer faults on any path.

Textures the engine builds from 4x4-block regions of other textures (`texture_build`, `007d4e20`, called
through the resource callback table; faithful source in
src/evil/shared/engine/source/engine/gfx/texture_builder.cpp, tests/replay/verify_texture_builder.py)
compose the blocks in a staging copy and tile each mip into the texture's memory with the console
library's tiler. Its enhanced override (P0047) has the texture's native image prepared again from what
the build wrote when the build ends, in place of the hook on the tiler that announced each tiled mip as
an address range.

The address-based texture path that engine textures used before is deleted: the speculative
texture loader jobs, the split low/high-mip stream bookkeeping and its history, retained old
texture versions, owned source snapshots, and the engine-resource branches of `upload_texture` and
`texture_view` (about 1,200 lines). An engine texture the native table does not own is drawn with
a placeholder, never read from guest memory (none in Earth patrol or orbit).

Still to do in piece 1: what remains on the address path is memory that is no engine resource:
render targets (resolved by surface, see [draw-interface.md](draw-interface.md)) and textures the
CPU writes (the dynamic-texture slots). Both get native ownership next. The lease registry now only
provides the lock that keeps a draw from copying a texture descriptor the engine is rewriting; its
pinning is unused and goes with it.

## Piece 4 moved up: the frame-rate unlock causes the shaking

The reported shaking (orbit planet, trees, sky jumping sideways, on both an Intel Arc and an RTX 5090)
is not the renderer. With `fps` above 30, `game_time_hook` in `native/src/hooks.cpp` rewrites the game's
tick rate every frame to match that frame's duration (`1/elapsed`, clamped to 30..1000, written to the
time-control period and to the game-time globals at `026bc880` +4/+8). The simulation was authored for a
fixed 30 Hz tick, so anything moved over time is computed with one frame's tick and shown with another's.

Confirmed on the owner's laptop: `D1_FPS=30` with `D1_TICK_RATE_FORCE=30` (a constant 30 Hz tick, as on
the console) removed the shaking, and game time matched real time (9.97 s per 10 s, against 8.9 s with
the variable tick). It never appeared in headless runs because at about one frame per second the rate is
always clamped to 30.

The fix is piece 4, not another timing patch. Chosen design: a fixed simulation tick at the frame
rate, one tick per frame, with no interpolation. The tick rate is now configured once at its source
and the per-frame rewrite is gone; see [frame-scheduler.md](frame-scheduler.md). The
systems that assume 30 ticks a second are fixed (P0140), and the default is 120.

## Acceptance for each piece

1. Builds on Windows and Linux in CI.
2. The full game launched into the same scenes as the baseline (orbit, Earth patrol, Tower), with frames
   compared against the baseline.
3. Measured: frame time and pacing, renderer CPU per frame and per draw, GPU time, memory, and the
   piece-specific counters (for piece 1: textures created, uploaded, dropped, and resident-mip changes).
4. The replaced code path is deleted, not kept behind a switch.

## Baseline

Current main (`259df30`) on Linux, lavapipe (software Vulkan), 640x360, Earth patrol:

| | |
|---|---|
| Draws per frame | 7,850 |
| Renderer CPU per frame | pre-pass 75.8 ms, pipelines 2.0, geometry 3.3, descriptors 4.1, commands 15.1, submit 1.4 |
| Recorded in parallel | 0% |
| Texture binds failed per report interval | about 1,380 (shown as black patches) |

The same scene with the build before 26 November (`4818e99`): pre-pass 10.7 ms and 100% recorded in
parallel.

## Target copies and read-backs (P0090)

The engine copies one render target into another through `00818ae0` / `00818ca0`, which choose by the two records:
`compute_copy` (`007e05c0`: another size or place), `copy_texture` (`007e0040`: the same size and format, drawn as a
texture) and `copy_depth` (`007e0ae0`: depth, then stencil, drawn through colour views). Only the first was native.
The other two made no copy at all: the draws they make on the console go through library calls the native device
layer leaves out, and nothing had replaced them. Now each is one image copy between the two fills, in order with
the context's draws (`native_render_target_copy`).

A target whose record has flag bit 3 is also copied to memory the CPU reads (`007dffc0`, record `+0x48`), a few
frames before the engine locks it: the 40x1 exposure result (records 2-4, `008439e0`), records 13-14 (`008a3620`) and
15-20 (`008cc630`). `native_render_target_read_back` records the copy where the engine asks for it, and the rows reach
that memory when the GPU has finished the submission. Before, the CPU read memory nothing had written.

## No console command memory (P0091)

The command lists have been native command buffers since P0023, but the engine still took console command memory for
each: 0x80000-byte blocks from a 99 MB pool (`ordering_init` `007ef7d0`, `ordering_list_memory` `007ef9c0`), a label
packet written at the list's end (`ordering_end_label` `007ef3a0`), and the console library's context set up on every
device (`gfx_device_init`, `worker_device_init` `007e5d50`). None of it is made now. The labels themselves stay: they are
the engine's order of lists, which the native submission reaches when the GPU has finished each.

This was checked over the whole executable first. Outside the console library, every engine function that writes
commands through a context is either replaced (`enhanced/`) or not reached: the GPU copy queue's three
(`007db340`, `007db4b0`, `007db2d0`), whose copies are done when they are queued (gpu_copy_queue.cpp). One
reader was missed and crashed the first run: `device_save_state` (`007db900`) copied the context's cached state and
resource tables, 51 KB, into every render view's snapshot. The enhanced save leaves them out. Anything else that used a
context would now fault instead of going unnoticed. With this no enhanced function calls the console library (the
ratchet's `Gnm helper calls` is 0). The engine's own code still calls it where nothing replaces it, for example
to size a render target's memory (`00819d20`) and to build the T# of a texture it makes (`007d3cb0`).

## The draw record is gone (P0094)

`ng::Draw` was one struct for three things: what the context has bound, what a draw call says, and a clear. Each draw
call reset part of it, copied its arguments in and handed it on by a kind tag. Now:

- `ng::Bound` is what a context has bound, in native form, kept from draw to draw; each setter works out its part.
- `ng::DrawCall` is a draw's own arguments: count, instances, first, indexed, its inline vertices.
- A clear is its mask and values. It no longer changes the context's primitive, which had the fixed state worked out
  again twice around every clear.

`native_draw*` and `native_clear` record into the context's list from these directly (`recording_draw`,
`recording_clear`). Streams and the index buffer are a native buffer and an offset into it: no engine address is kept,
subtracted from a base or checked against a range. Deleted: `capture_live`, the push through a thread-local device, the
draw kinds, the pre-pass (its one job left, a buffer's first upload, went next: see "One way to draw"), pass tags and their
statistics.

The rest of the capture model went with it: texture leases and epochs, per-source texture identities, epoch cohorts,
image lifetime tokens and mip source choice had no user left. The gate that keeps an engine resource event and a
setter apart is a plain reader/writer lock (`ng::resource_gate`).

An engine buffer or texture asset is read where the engine hands its memory over, in that call, with one check that the
memory is readable. The two-step capture and re-validation of mapping identities is gone.

## One way to draw

After the draw record there were still two ways to record a draw: at once into the open pass, or through a "run" under
the renderer's lock (about 130 of 8,000 a frame in Earth patrol). A run looked its targets up again, uploaded buffers
its draw was the first to need, looked every texture up again and marked all state due again. Now there is one,
`Renderer::recording_draw`:

- **A loaded buffer is native from its bind.** `engine_buffer_bind` takes device-local memory, writes the engine's bytes
  to a staging page and returns; the copies are recorded ahead of the next lists submitted (`record_buffer_copies`), so
  ahead of any draw that can name the buffer. Before, the bytes went to a second copy in host memory, then a queue, then
  a loader thread, and a draw that came first uploaded its own. A list never takes the last submission slot: it is kept
  for the upload list.
- **A draw that samples an attachment of its pass** says so by its slots (`AttachmentRead`). `read_attachments` decides
  what each reads: the attachment in place (not written by the draw, or only its other aspect), the attachment at the
  draw's own pixel (a Vulkan 1.4 local read), or a copy (`snapshot_attachments`, the one case that takes the lock). Only
  those slots' views change, for that draw. This is Vulkan's rule for reading what is being rendered; no PS4 state is
  involved.
- What an open pass's draws read and wrote ends with the pass (`end_pass`). Before, a copy made for one pass could be
  taken for the next pass's on the same targets when only draws without render-target textures came between.
- A render-target record's fill number never wraps to 0 (`nb::begin_fill`). It did once in 4096 fills, and a reference
  with fill 0 is the plain record id, which means no target: everything drawn into that target was dropped until its
  next fill (seen as "skipped: no target", up to 300 draws in one frame).
- The slice of a layered target a pass renders is the binding's (`ListRecording::slice`). It was kept in the shared
  image, where two lists recorded at once could change each other's.

### What it costs (measured 2026-12-22, `perf` on Earth patrol, lavapipe)

- A draw with its setters, everything included: 3.3 us of CPU, of which the software driver and its allocations 1.8 us and
  ours 1.5 us. (An earlier figure of 1 us left out the library calls our code makes.) Ours is 0.55 us now:
  - Statistics read the clock about ten times a draw and bumped counters all four job threads share. One draw in 64 is
    timed, into the list's own counts.
  - A list's recording (`ListRecording`) is used again instead of allocated, about 30 a frame.
  - Setters only note what changed (`nb::ContextState::changed`); the next draw works it out once (`settle`). The engine
    sets a material slot by slot and often sets state again before drawing with it.
  - Where a buffer is, is read without a lock (`Renderer::places`), and the gate that keeps resource events apart from
    draws gives each thread a lock of its own (`ng::ResourceGate`).
  - The attachments a draw samples are looked for when its textures or the targets changed.
  What is left is mostly reads that miss the CPU's caches, which the rasteriser shares here.
- A list takes its submission slot before anything is looked up for it (`nd::recording`). What a list names is kept
  from being freed from that number on; a list whose first item was a draw looked its textures up first, and one
  replaced in between was freed under the GPU. 60 resources changed inside that window in one load; it fits a crash seen
  once in the driver (a shader reading 2.8 MB past a texture's base, unmapped).
- One job thread spent 350 to 400 ms a frame spinning: a submission's results (occlusion counts, targets read back) were
  written by the completion thread or by whoever retired the submission, and the second waited for the first in a yield
  loop, with the renderer's lock held. Now only the completion thread writes them (`completion_loop`), a submission is
  retired once they are written, and what has to wait sleeps (`std::atomic::wait`). The job threads' CPU went from 548 to
  196 ms a frame.
- A list starting emptied its submission slot's command and descriptor memory (`vkResetCommandPool`) on the job thread,
  with the renderer's lock held. The completion thread does it now (`clean_slot`), as soon as the GPU is done with the
  slot and what waited for its results has run; a slot is used again once it is empty (`cleaned`). Earth patrol on
  lavapipe, 640x360, 12 ticks a frame, about 100 frames profiled, one run each: the game's, job and async threads' CPU
  78.8 -> 61.9 ms a frame (`begin_record` 10.5 ms of it before, under 1 ms after), median wait for the lock 13.8 -> 2.7 ms.
  The driver's work moved to a thread nothing waits for; it did not get less. A GPU driver's reset costs less than
  lavapipe's, which frees every recorded command by itself, so expect less from this there.
  Checked with the validation layer in the patrol: no command or descriptor memory reset while in use.
- What is left of long holds of the renderer's lock on lavapipe (up to 1.8 s, with no CPU used) is that driver making an
  image view, which waits for its queue. Not expected of a GPU driver; to be looked at in a real run's statistics
  ("waiting for the renderer lock").

### What it costs with a GPU that takes no time (measured 2026-12-25)

lavapipe hides the renderer's own cost: three quarters of what a draw took here was that driver. So Earth patrol was run on a
stand-in Vulkan library that records nothing and completes submissions at once (outside the repo), 1/120 s a frame, 8,700
draws, two slow cores. A frame is then what the CPU takes: 20 to 21 ms of CPU time over all threads, 46% of it the
engine's own code, 30% ours, 17% the kernel's (threads put to sleep and woken).

- What a draw reads of its pipeline is in two cache lines (`Pipeline::cb_read`, `words_read`...), not in its shaders' results.
- A draw's parameters and a vertex stream are written where they are read. A struct written field by field and then copied
  whole stalls until the writes are done; that was most of `native_draw_indexed` and of `catch_up`.
- The device's context and number are looked up once a draw, not five times.
- Dynamic state is set value by value where it differs, stencil operations only for a stencil test; push constants only
  for the slots the pipeline's shaders read. About 30,000 driver calls a frame before, 26,500 after (from their totals).
- The late latch asks first whether a stage's camera is a scene's (one in nine is), without a lock.

| | before | after |
|---|---|---|
| `native_draw_indexed`, all of it, CPU time a frame | 3.46 ms | 2.63 ms |
| Frame time (before: 2 runs; after: 4) | 12.0 and 12.4 ms | 10.9 to 11.5 ms |

What a real driver takes for its calls is not measured, nor what a frame waits for with more cores than two.

Then the engine's own code, where SIMD or fetching ahead can help (P0148 to P0150, all to the bit the original's results):

- `mesh_draw` (`00845f10`): a call looked at some 230 instances one by one to draw 22. Their flags are read 32 at a time,
  and what the next draws need is fetched ahead. Its own time and that of the two small functions it took in: about 5%
  of all CPU time before, 2.8% after.
- Culling without occlusion ([visibility.md](visibility.md)): eight objects at a time.
- Music and voices ([findings-log.md](findings-log.md), Vorbis): on the sound thread. In 300 s of the game with both decoders run
  side by side, 88 million calls and no difference.

The machine's speed changed by up to 20% from run to run, more than the gain, so parts are compared with a job nothing changed
(`0023c9b0`), two runs each: the render jobs (`00810660`) took 1.49 and 1.57 of its time before, 1.45 and 1.43 after; the visibility job
(`00838d50`) 0.28 before, 0.21 after. The sound thread took 1.2 and 1.7 ms a frame before, 0.92 and 0.98 after.

## No console surface layout (P0093)

The console library's texture layout was still computed in three places, and nothing read the results but a memory size:

- The textures the tag system makes (`tag_texture_create` `007d3cb0`): a T# built, and memory allocated for its tiled
  size, though texture_build hands the native texture its mips. Now no T#, and the size (`tag_texture_size`
  `007d3ba0`) is its mips' bytes. The allocation itself stays: the engine ages and evicts a made texture by its block in
  the streaming pool (`000de3b0`, `000e3f60`); a first version without one crashed there.
- `strip_texture_build` (`007e5990`), a 3072 x 32 single-channel texture made from a file at the device's setup
  (`007ca770`). It had no native texture before.
- What a render target takes of the engine's region (`render_target_memory` `00819d20`): its texels' bytes in rows,
  instead of the tiled, padded surface with its HTILE and CMASK. The rows' length is the pitch the CPU is given.

With these, no engine code reaches the console library's texture constructors. d1-native's reimplementation of them
(the layout solver, its small-surface shortcut and the differential against the original) is deleted, and reaching
`00f83530` or `00f83ab0` is a logged blocker that stops the game.
