#pragma once
// The native renderer's side of the engine's device layer (engine/gfx/device_context: the enhanced
// cmdlist_begin, cmdlist_begin_inherit, cmdlist_end, cmdlist_end_worker and device_submit_queued in
// enhanced/). The engine's own record ring orders the lists; these attach the renderer's list of the
// context's work to the engine's command-list record.
#include <cstdint>
#ifdef D1_DX12
#include "native_query_result.h"
#endif

#include "backend/latch_row.h"

namespace d1 {
struct NativeSubmission;
// A list starts on the device's context (before the record registers it with the ordering system).
void device_list_begin(uint64_t device);
// DX12 saves view bindings directly in the enhanced saved state.
void device_list_save(uint64_t device, uint64_t saved);
// A worker list inheriting a render view's saved state: the view's constant buffers, and the pass of
// every other list inheriting that view this frame.
void device_list_inherit(uint64_t device, uint64_t saved);
// The list closes: recorded, and attached to its command-list record for the submit (before the record
// is marked ready).
void device_list_close(uint64_t device, uint64_t record);
// The context's targets were bound (set_render_targets, bind_single_rt, restore_viewport_and_targets):
// the draws after it are a new pass.
void device_list_new_pass(uint64_t device);
// The targets the device now renders to, as the engine's target set names them: each one's record
// fill (fill << 8 | id, written into the set's record ids where 0081b130 copied the record; a plain id:
// none named, a display buffer). Called by the target setters.
void device_list_targets(uint64_t device, const uint32_t* colour, uint32_t depth);
// The depth target's fill reference the device's setters named last (device_list_targets).
uint32_t device_list_depth(uint64_t device);
// The device's draw state as its setters set it (the native context's: draws read it here, not from
// the engine's device struct). Each setter that changes one of these calls its push.
void native_ctx_shaders(uint64_t device, const void* vs, const void* ps);
void native_ctx_layout(uint64_t device, const void* layout);
// A vertex layout made and destroyed (vertex_layout_create / destroy): the native backend's layout object,
// whose start is the engine's layout (backend/vertex_layouts.h).
void* native_vertex_layout_create(const void* elements, int32_t count, const uint32_t* strides);
void native_vertex_layout_destroy(void* layout);
void native_ctx_texture(uint64_t device, uint32_t stage, uint32_t slot, const void* texture);
void native_ctx_sampler(uint64_t device, uint32_t stage, uint32_t slot, const void* sampler);
void native_ctx_textures_clear(uint64_t device);  // (every texture and sampler: none)
void native_ctx_viewport(uint64_t device, const uint32_t* xywh, float zmin, float zmax);
#ifdef D1_DX12
void native_ctx_raster(uint64_t device, float units, float scale);
#else
void native_ctx_raster(uint64_t device, uint32_t preset);
#endif
// The fixed-function setters' native state (blend, depth, stencil, cull, depth bounds), after each change.
struct NativeFixedState;
void native_ctx_depth_bounds(uint64_t device, float lo, float hi);
void native_ctx_fixed(uint64_t device, const NativeFixedState* state);
void native_ctx_draws_on(uint64_t device, uint8_t on);
// The engine context the device records on now (device->context; 0: none): set where the device sets it.
void native_ctx_context(uint64_t device, const void* context);
// A texture the engine makes itself, described at the call (no T# exists for it): format is the engine's
// data format (surface format | channel type << 8 | channel selects << 12), the size and the mips; its
// contents come from the engine's writes (native_engine_texture_write). False when the native renderer
// cannot make it (the engine treats that as its constructor failing).
// True when the engine texture object carries its native texture (the mark native_engine_texture_create
// and the native texture entry leave in it): the native answer to "is this a texture", asked by the
// texture setters instead of the T# type field the PS4 checked (00f84710).
bool native_engine_texture_described(const void* object);
bool native_engine_texture_create(void* object, uint32_t handle, uint32_t format, uint32_t width, uint32_t height,
                                  uint32_t mips);
// A sampler tag's data loaded: its native samplers are made from the console's descriptor in it (16 bytes), and the
// descriptor's place names them from here on (what the sampler setters are handed).
void native_sampler_loaded(void* descriptor);
// The bytes a texture of the engine's data format takes, its mips one after another (0: no native format, or no size).
uint64_t native_texture_bytes(uint32_t format, uint32_t width, uint32_t height, uint32_t mips);
// The engine freed the object of a texture made so (any other object: nothing): its native texture ends.
void native_engine_texture_freed(const void* object);
// The engine wrote rows of a texture made so (rows of row_bytes, stride apart, from level 0's top-left
// texel): the native image takes them as they are.
void native_engine_texture_write(const void* object, const uint8_t* src, uint32_t stride, uint32_t row_bytes, uint32_t rows);
void native_ctx_resources(uint64_t device, const void* textures /*7 x 16 pointers*/, const void* samplers /*7 x 16*/);
void native_ctx_index(uint64_t device, uint32_t handle, const void* object);
// The record fill a record can be named by now (fill << 8 | id); the enhanced 0081b130 writes it.
uint32_t native_render_target_fill(uint32_t id);
// present_prepare put display buffer `index` (w x h) in record 1 (00818e20): record 1's fill is that buffer.
uint32_t native_display_record(uint32_t index, uint32_t w, uint32_t h);
// A colour binding of record id: its fill reference and the slice it renders (nb::kSliceShift).
uint32_t native_render_target_binding(uint32_t id);
// render_target_select_slice (0081a2a0): record id's colour target renders slice `slice` alone.
void native_render_target_slice(uint32_t id, uint32_t slice);
// The draws, clears and resource setters the engine's device layer makes (enhanced/.../device_context.cpp):
// a draw on the context's list (caller: the engine call site, for diagnostics), a clear of the targets mask
// names, constants allocated and bound, a vertex stream or index buffer bound, a compute copy.
void native_draw(uint64_t device, uint32_t prim, uint32_t count, uint32_t instances, uint64_t caller);
// The engine filled render-target record id's target (00819f20): the native image is made from what it asks for.
// format: the engine's format code; memory: the record's place in the engine's region, which names the surface.
struct NativeTargetFill {
    uint32_t id;
    uint16_t width, height, slices;
    bool depth;
    uint32_t format;
    uint64_t memory;
};
uint32_t native_render_target_filled(const NativeTargetFill& target);
// What the record's users sample (0081a330), stated by the engine's call: the target itself, its depth target's
// stencil plane, or (a record with no target) memory of its own that the CPU writes. Both return the fill's
// reference, ~0u when there is none.
enum class NativeTargetSource : uint32_t { Target, Stencil, Memory };
uint32_t native_render_target_view(const NativeTargetFill& target, NativeTargetSource source);
// The CPU wrote such memory (dynamic_texture_unlock): rows pitch bytes apart, taken into the record's image now.
void native_render_target_written(uint32_t id, const void* rows, uint32_t pitch);
// A render target (fill references) copied whole into another of its kind, colour or depth and stencil, in order with
// the context's draws; and one copied to memory the CPU reads (rows pitch bytes apart, there once the GPU has
// finished the list).
void native_render_target_copy(uint64_t device, uint32_t src, uint32_t dst);
void native_render_target_read_back(uint64_t device, uint32_t src, uint64_t memory, uint32_t pitch);
// Whether a texture object names something native: an engine texture's, or a render target's fill.
bool native_texture_named(const void* object);
// Whether a fill reference names a target the backend made.
bool native_render_target_bound(uint32_t reference);
// draw_fullscreen's draw (007e2cb0): a three-vertex rect list with the shaders it bound.
void native_draw_fullscreen(uint64_t device, uint64_t caller);
// One of the engine's synchronisation calls (gpu_flush_wait, flush_render_targets, resolve_depth): the
// context's earlier rendering becomes visible to its later reads (a barrier at this point in its stream).
void native_gpu_sync(uint64_t device);
// flush_render_targets / resolve_depth: the named targets made readable (register words: colour
// RenderTargetRegs, 11 words each; depth DepthTargetRegs, 13 words; either may be absent).
void native_gpu_flush_targets(uint64_t device, const void* const* colour, const uint32_t* records, int n, uint32_t depth /*fill reference*/);
#ifdef D1_DX12
void native_draw_indexed_patch(uint64_t device, uint32_t technique, uint32_t first, uint32_t count);
#endif
void native_draw_indexed(uint64_t device, uint32_t prim, int32_t first, uint32_t count, uint32_t instances, uint64_t caller);
// n (up to 64) such draws of one instance each in a row, which differ only in the 64 bytes each finds in the vertex
// stage's constants `slot`: its matrix. One draw where the bound program can take its matrix by the instance (P0236).
void native_draw_indexed_matrices(uint64_t device, uint32_t prim, int32_t first, uint32_t count, uint32_t slot, const void* const* matrix, uint32_t n,
                                  uint64_t caller);
void native_draw_quads(uint64_t device, uint32_t prim, uint32_t first, int32_t prims, uint64_t caller);
void native_draw_inline(uint64_t device, uint32_t prim, int32_t prims, const void* data, int32_t stride, uint64_t caller);
// clear(): the masked targets of the device's current list to the values the engine clears to (the
// colour; the depth as written, after the device's depth direction; the stencil, and its write mask).
struct NativeClearValues { float color[4]; float depth; uint8_t stencil, stencil_write_mask; };
void native_clear(uint64_t device, uint32_t mask, const NativeClearValues& values);
uint64_t native_alloc_constants(uint64_t device, uint32_t stage, uint32_t slot, uint32_t bytes);
// Constant memory on the device's context (the list's arena; align_log2 as the engine passes it).
// Rows for the late latch (backend/camera_latch.h) with the device's list; null: none.
nb::LatchRow* native_latch_rows(uint64_t device, uint32_t scene, uint32_t n, const float* const* addresses);
uint32_t native_latch_scene(const nb::LatchFrame& frame);
void* native_alloc_constants_raw(uint64_t device, uint32_t bytes, uint32_t align_log2);
// The device context's end-of-pipe interrupt (the list signals its completion when the GPU finishes it).
void native_end_of_pipe_interrupt(uint64_t device);
// Occlusion: the samples the draws pass from here (end false) to here (end true), written to counters.
#ifdef D1_DX12
void native_occlusion_counters(uint64_t device, bool end, uint32_t& ticket, NativeQueryResult result);
void native_predicate_begin(uint64_t device, uint32_t ticket, bool visible);
#else
void native_occlusion_counters(uint64_t device, bool end, uint64_t* counters);
// Predication: the draws until native_predicate_end run only if the query's samples passed (visible).
void native_predicate_begin(uint64_t device, const uint64_t* counters, bool visible);
#endif
void native_predicate_end(uint64_t device);
// The engine created an index buffer from its own data (index_buffer_create): the buffer is an engine
// resource from here, its native allocation filled once with the bytes it was created with.
void native_index_buffer_created(uint32_t handle);
// The same for a vertex buffer the engine creates (vertex_buffer_create).
void native_vertex_buffer_created(uint32_t handle);
// Memory the GPU reads in place for a vertex buffer the engine writes (the kind vertex_buffer_lock locks),
// bytes long: at its creation (*buffer 0: a new native buffer, its reference written there for the engine's
// object to keep) and at each lock (the same buffer, new memory). nullptr without a renderer, or when none is
// left (a logged blocker).
void* native_vertex_buffer_memory(void* object, uint32_t* buffer, uint64_t bytes);
// A vertex or index buffer's object freed (tag_object_free): the native buffer its reference names, if that
// is the object's.
void native_buffer_free(uint32_t buffer, uint64_t object);
// A package resource pool destroyed (resource_pool_destroy, 0006fbc0): before its teardown (returns whether
// the registry began retiring it) and after (its native textures, buffers and shaders end).
bool native_resource_pool_destroying(uint32_t pool);
void native_resource_pool_destroyed(uint32_t pool, bool retiring);
// The engine wrote an engine texture's memory (texture_build): its native image is prepared again from it.
// The engine's texture builder composed mips first_level.. of texture (a tag handle) in linear 4x4 blocks,
// mip after mip, each ng::engine_texture_build_mip_bytes long: the native texture takes them as they are.
// The engine built a shader from a binary embedded in the executable: its native shader (ng::engine_shader_built).
void native_shader_built(void* obj, bool vs, const void* code, uint32_t code_bytes, const void* fetch, uint32_t fetch_bytes);
void native_texture_built(uint32_t handle, const uint8_t* blocks, uint32_t first_level, uint32_t levels);
// The size of the texture a build composes (described when the engine made it); false: none.
bool native_texture_build_size(uint32_t handle, uint32_t* width, uint32_t* height);
uint64_t native_texture_build_mip_bytes(uint32_t block_bytes, uint32_t width, uint32_t height, uint32_t level);
// A constant buffer bound for a stage's slot (the engine's Gnm stage number), addr null: none.
void native_bind_constants(uint64_t device, uint32_t stage, uint32_t slot, const void* addr, uint32_t bytes);
// The engine's set_vertex_stream / set_index_buffer bound a buffer (the object its handle names).
void native_vertex_stream(uint64_t device, uint32_t stream, uint32_t handle, const void* buffer, uint32_t offset, uint32_t vertices);
void native_index_buffer(uint64_t device, uint32_t handle, const void* buffer);
// The tag system binds a texture's high mips and then applies both mip handles (tag_resource_event, 000cb940,
// P0071): one change to the native texture, made at the apply.
// The engine's resource bind and re-point callbacks' leaves (resource_callbacks.cpp, P0073).
void native_texture_bound(void* object, uint32_t handle, uint64_t address, bool repoint);
void native_buffer_bound(void* object, uint32_t handle, bool index, bool repoint);
void native_shader_bound(void* object, uint32_t handle, uint64_t address, bool vs, bool repoint);
void native_texture_mips(void* object, uint32_t handle, uint64_t low, uint64_t high);  // (the mip callback)
bool native_texture_resident(const void* object);
void native_resource_publish_begin();  // (the buffer leaves' field writes and native buffer, published together)
void native_resource_publish_end();
void native_texture_mips_pair_begin();
void native_texture_mips_pair_end();
void native_compute_copy(uint64_t device, uint32_t src /*fill references*/, int32_t sx, int32_t sy, int32_t w, int32_t h, uint32_t dst,
                         int32_t dx, int32_t dy);
// The record's list, taken for submission (its work, labels and end-of-pipe events).
NativeSubmission* native_device_capture_record(uint64_t record);
}  // namespace d1
