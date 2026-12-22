// Enhanced device layer (P0023): the engine's command-list records carry the native renderer's lists.
//
// The faithful functions (src/evil/shared/engine/source/engine/gfx/device_context.cpp) record console
// command buffers and submit them through Gnm. Here the context's work is the renderer's list for that
// context (native/src/device_lists.h): a list starts with the record, is closed and attached to the record
// before the record is marked ready, and the engine's own submit ring decides the order the lists reach
// the GPU queue. Everything else is the faithful code: the record ring, ordering labels, flip samples and
// flip rate, the wait for the GPU to be no more than two frames behind. Changes from the faithful code
// are marked P0023.
#include "engine/gfx/device_context.h"
#include "engine/gfx/render_target_records.h"
#include "engine/tag/tag_handle.h"

#include <cstring>
#include <initializer_list>
#include <utility>

#include "device_lists.h"
#include "native_fixed_state.h"
#include "engine/gfx/builtin_shaders.h"
#include "frame_latency.h"
#include "native_submission.h"

namespace d1::engine::gfx {

namespace {
constexpr uint64_t kOrdering = 0x026e4840;
int sample_index(int64_t n) { return int(int32_t(n)) % 8; }  // (C remainder of the low 32 bits, as the original)
void mark_ready(CmdListRecord* r) {
    int32_t seen = __atomic_load_n(&r->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&r->ready, &seen, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
}
}  // namespace

namespace {
// The fixed-function setters' native state handed to the native context after each change (P0084).
void push_fixed(GfxDevice* d) { native_ctx_fixed(uint64_t(d), &fixed_state(d->state_25d0)); }
// The device's whole draw state handed to the native context (the setters that change several parts,
// or call the engine's functions that do).
void push_ctx(GfxDevice* d) {
    const uint64_t dev = uint64_t(d);
    push_fixed(d);
    native_ctx_shaders(dev, d->vs, d->ps);
    native_ctx_layout(dev, d->layout);
    native_ctx_index(dev, d->index_handle, d->index_buffer);
    native_ctx_resources(dev, d->textures, d->samplers);
    native_ctx_viewport(dev, d->viewport_xywh, d->viewport_z[0], d->viewport_z[1]);
    native_ctx_raster(dev, d->poly_offset_preset);
    native_ctx_draws_on(dev, d->flag_26);
    native_ctx_context(dev, d->context);
}
}  // namespace
D1_GAME_ABI CmdListRecord* cmdlist_begin_enhanced(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    const uint32_t index = g->next_record++;
    CmdListRecord* r = &g->records[index];
    game_function<D1_GAME_ABI void(CmdListRecord*)>(0x0006ac60)(r);
    int32_t seen = __atomic_load_n(&r->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&r->ready, &seen, 0, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    r->order_slot = 0;
    r->submit_count = 0;
    r->final_close = 0;
    r->count_730 = 0;
    r->count_830 = 0;
    r->count_930 = 0;
    std::memset(r->dcb_ranges, 0, 0x604);
    game_function<D1_GAME_ABI void(void*, int32_t*)>(0x007ef890)(&image_global<uint8_t>(kOrdering), &r->order_slot);
    device_list_begin(uint64_t(device));  // P0023: the context's native list starts here
    device->record = r;
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007dc270)(device, 0);
    const uint32_t ci = g->context_index;
    GfxContext* c = &device->contexts[ci];
    device->context = c;
    native_ctx_context(uint64_t(device), device->context);
    c->cached_1cb = 0xFF;
    c->cached_1c9 = 0xFFFF;
    c->cached_1c5 = 0xFFFFFFFF;
    c->cached_f2 = 0xFF;
    c->cached_f0 = 0xFFFF;
    c->cached_d0[3] = -1;
    c->cached_d0[2] = -1;
    c->cached_d0[1] = -1;
    c->cached_d0[0] = -1;
    std::memset(c->cached_fa, 0xFF, sizeof c->cached_fa);
    r->context_index = g->context_index;
    game_function<D1_GAME_ABI void(void*, GfxContext**)>(0x007ef9c0)(&image_global<uint8_t>(kOrdering), &device->context);
    return r;
}
D1_ENHANCED(007dcce0, cmdlist_begin_enhanced);

D1_GAME_ABI void cmdlist_begin_inherit_enhanced(GfxDevice* device, CmdListRecord* record, uint64_t,
                                                const SavedDeviceState* saved) {
    // P0026: the device state the faithful function restores, without the console context's.
    device->record = record;
    void* ordering = &image_global<uint8_t>(kOrdering);
    auto reset = game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007dc270);
    if (saved == nullptr) {
        reset(device, 0);
        device->context = &device->contexts[device->globals->context_index];
        native_ctx_context(uint64_t(device), device->context);
        record->context_index = device->globals->context_index;
        game_function<D1_GAME_ABI void(void*, GfxContext**)>(0x007ef9c0)(ordering, &device->context);
    } else {
        reset(device, 1);
        device->context = &device->contexts[saved->context_index];
        native_ctx_context(uint64_t(device), device->context);
        record->context_index = saved->context_index;
        game_function<D1_GAME_ABI void(void*, GfxContext**)>(0x007ef9c0)(ordering, &device->context);
        for (uint32_t i = 0; i < 4; i++) {
            device->targets[i] = saved->targets[i];
            device->target_flags[i] = saved->target_flags[i];
        }
        device_list_targets(uint64_t(device), device->target_flags, saved->depth_record);  // (P0062: the saved depth fill)
        device->depth = saved->depth;
        device->state_25ac = saved->state_180;
        device->state_25b0 = saved->state_184;
        device->flag_26 = saved->flag_49;
        device->stencil_preset = saved->state_2c;
        device->stencil_ref = saved->state_44;
        device->flag_24 = saved->flag_48;
        for (int i = 0; i < 6; i++) device->state_25d0[i] = saved->state_188[i];
        for (int i = 0; i < 4; i++) device->viewport_xywh[i] = saved->viewport_xywh[i];
        device->viewport_z[0] = saved->viewport_z[0];
        device->viewport_z[1] = saved->viewport_z[1];
        for (int i = 0; i < 4; i++) device->scissor[i] = saved->scissor[i];
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de4a0)(device, saved->preset_28);
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de590)(device, saved->preset_34);
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de640)(device, saved->preset_30);
        const uint8_t on = saved->depth_bounds_on;  // (B0010 kept: the enable changes only with the bounds)
        if (device->depth_bounds_on != on &&
            !(device->depth_bounds[0] == saved->depth_bounds[0] && device->depth_bounds[1] == saved->depth_bounds[1])) {
            fixed::depth_bounds(fixed_state(device->state_25d0), on);
            device->depth_bounds_on = on;
            device->depth_bounds[0] = saved->depth_bounds[0];
            device->depth_bounds[1] = saved->depth_bounds[1];
        }
        // The constant buffers the faithful function clears (VS slot 0) through the native binding.
        native_bind_constants(uint64_t(device), 2, 0, nullptr, 0);
        device->ps = saved->ps;
        device->vs = saved->vs;
        device->state_25f0 = saved->cue_mode;
        const void* dummy = &image_global<uint8_t>(0x026df2b4);
        for (int st = 0; st < 7; st++)
            for (int sl = 0; sl < 16; sl++) {
                if (saved->sampler_set[st][sl] != 0) device->samplers[st][sl] = saved->samplers[st][sl];
                const void* t = saved->textures[st][sl];
                if (saved->texture_set[st][sl] != 0 && t != device->textures[st][sl])
                    device->textures[st][sl] = game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t) ? t : dummy;
            }
    }
    push_ctx(device);
    // P0023: the worker's native list starts with the render view's constant buffers and pass
    device_list_begin(uint64_t(device));
    device_list_inherit(uint64_t(device), uint64_t(saved));
}
D1_ENHANCED(007dd6a0, cmdlist_begin_inherit_enhanced);

D1_GAME_ABI void cmdlist_end_enhanced(GfxDevice* device, uint64_t, int32_t kind) {
    // (The faithful function makes room for its end packets in the console command buffer; nothing is
    // written there natively.)
    const uint32_t need = kind == 1 ? 0x118 : 0x18;  // (still the segment size 007db810 records)
    GfxContext* c = device->context;
    const bool flush_label = image_global<uint8_t>(0x026df291) == 0 || kind == 1;
    game_function<D1_GAME_ABI void(void*, bool, int32_t, CmdListRecord*, GfxContext*)>(0x007ef3a0)(
        &image_global<uint8_t>(kOrdering), flush_label, device->record->order_slot, device->record, c);
    if (kind == 1) {
        GfxGlobals* g = device->globals;
        g->prev_label = g->last_label;
        const uint8_t* labels = image_global<uint8_t*>(kOrdering);
        std::memcpy(&g->last_label, labels + uint64_t(uint32_t(device->record->order_slot)) * 8, 4);
        // P0026: no console command-buffer write (00f81220)
    }
    game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
        device->record, device->context, 2, need, 1);
    device->context->dcb_begin = device->context->dcb_cursor;
    device->context->ccb_begin = device->context->ccb_cursor;
    device->record->final_close = kind != 0;
    device_list_close(uint64_t(device), uint64_t(device->record));  // P0023: attached before it is ready
    mark_ready(device->record);
    // P0023: queued always. The work is the native list, not console command bytes, so the record's
    // console ranges (the faithful condition) are no measure of whether the list holds anything.
    CmdListRecord* r = device->record;
    GfxGlobals* g = device->globals;
    ++g->ring_count;
    const uint32_t head = g->ring_head;
    g->ring[head & 0x3F] = r;
    ++g->queued;
    r->count_930 = head & 0x3F;
    ++g->ring_head;
    g->context_index ^= 1;
    device->record = nullptr;
    device->context = nullptr;
    native_ctx_context(uint64_t(device), device->context);
}
D1_ENHANCED(007dcec0, cmdlist_end_enhanced);

// The context's end-of-pipe interrupt, natively (P0039), then the faithful end and submit.
D1_GAME_ABI void cmdlist_end_and_submit_enhanced(GfxDevice* device) {
    native_end_of_pipe_interrupt(uint64_t(device));
    game_function<D1_GAME_ABI void(GfxDevice*, uint64_t, int32_t)>(0x007dcec0)(device, 0, 1);
    game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dd060)(device);
}
D1_ENHANCED(007dce80, cmdlist_end_and_submit_enhanced);

D1_GAME_ABI void cmdlist_end_worker_enhanced(GfxDevice* device) {
    // P0023: no "nothing recorded" test on the console command buffers (the work is the native list): every
    // worker list gets its end label, as a list that recorded draws did on the console.
    GfxContext* c = device->context;  // (no room made for end packets in the console command buffer)
    const uint32_t flush = image_global<uint8_t>(0x026df291) ^ 1u;
    game_function<D1_GAME_ABI void(void*, uint32_t, int32_t, CmdListRecord*, GfxContext*)>(0x007ef3a0)(
        &image_global<uint8_t>(kOrdering), flush, device->record->order_slot, device->record, c);
    const uint32_t prev = device->globals->prev_label;
    const uint32_t completed = *image_global<uint32_t*>(kOrdering + 0x20);
    game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
        device->record, device->context, 3, 0x18, 1);
    device->context->dcb_begin = device->context->dcb_cursor;
    const bool behind = (completed - prev) >> 31;
    device->context->ccb_begin = device->context->ccb_cursor;
    device_list_close(uint64_t(device), uint64_t(device->record));  // P0023: attached before it is ready
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    mark_ready(device->record);
    device->context = nullptr;
    native_ctx_context(uint64_t(device), device->context);
    device->record = nullptr;
    if (image_global<uint8_t>(0x018dcc30) != 0 && !behind) game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dd060)(device);
}
D1_ENHANCED(007de950, cmdlist_end_worker_enhanced);

// The target-binding calls (P0024, P0026): the device's cached targets as the faithful functions leave
// them, then a new pass on the context's native list. No console context writes.
D1_GAME_ABI void set_render_targets_enhanced(GfxDevice* device, const RenderTargetSet* set) {
    if (device->context == nullptr) return;
    for (uint32_t i = 0; i < 4; i++) {
        bool bind = false;
        if (set->enabled[i] == 1) {
            uint32_t format = game_function<D1_GAME_ABI uint32_t(const RenderTargetRegs*)>(0x00f82b00)(&set->targets[i]);
            const uint32_t f = format & 0xFF;
            bind = f <= 0x16 && f != 0 && (f | 2) != 0xF &&
                   game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d980)(&format, 0) &&
                   game_function<D1_GAME_ABI bool(uint32_t*, uint32_t)>(0x00f7d780)(&format, 0) && uint8_t(format) != 0;
        }
        device->targets[i] = bind ? set->targets[i] : RenderTargetRegs{};
        device->target_flags[i] = bind ? set->target_flags[i] : 0;
    }
    const bool depth = set->depth_enabled == 1 &&
                       game_function<D1_GAME_ABI int(const DepthTargetRegs*)>(0x00f7e440)(&set->depth) != 0;
    device->depth = depth ? set->depth : DepthTargetRegs{};
    if (set->width != 0 && set->height != 0)
        game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
            device, 0, 0, set->width, set->height, 0.0f, image_global<float>(0x0165fe98));  // set_viewport_scissor
    device_list_targets(uint64_t(device), device->target_flags, depth ? set->depth_record : 0);
    device_list_new_pass(uint64_t(device));
}
D1_ENHANCED(007dfd10, set_render_targets_enhanced);

D1_GAME_ABI void bind_single_rt_enhanced(GfxDevice* device, const RenderTargetRegs*) {
    // (The faithful function changes no device state: it binds the target on the console context only.)
    device_list_new_pass(uint64_t(device));
}
D1_ENHANCED(007e0240, bind_single_rt_enhanced);

D1_GAME_ABI void restore_viewport_and_targets_enhanced(GfxDevice* device) {
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    native_ctx_shaders(uint64_t(device), device->vs, device->ps);
    device_list_new_pass(uint64_t(device));
}
D1_ENHANCED(007e0430, restore_viewport_and_targets_enhanced);

// The draws, clears and resource setters: the native renderer's (P0025). The console command-buffer writes
// the faithful functions make (primitive type, index buffer and size, instance count, the constant engine's
// pre- and post-draw, V#s, the draw packets) are not made at all.
D1_GAME_ABI void draw_indexed_enhanced(GfxDevice* device, uint32_t prim, uint64_t, int32_t first_index, uint32_t count) {
    if (device->flag_26 == 0) return;
    native_draw_indexed(uint64_t(device), prim, first_index, count, 1, uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e15d0, draw_indexed_enhanced);

D1_GAME_ABI void draw_indexed_instanced_enhanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t,
                                                 uint32_t instances, uint64_t, int32_t first_index) {
    if (device->flag_26 == 0) return;
    native_draw_indexed(uint64_t(device), prim, first_index, count, instances ? instances : 1,
                        uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e16a0, draw_indexed_instanced_enhanced);

D1_GAME_ABI void draw_instanced_enhanced(GfxDevice* device, uint32_t prim, uint32_t count, uint64_t, uint32_t instances) {
    native_draw(uint64_t(device), prim, count, instances, uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e1710, draw_instanced_enhanced);

D1_GAME_ABI void draw_enhanced(GfxDevice* device, uint32_t prim, uint32_t count) {
    native_draw(uint64_t(device), prim, count, 1, uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e17c0, draw_enhanced);

D1_GAME_ABI void draw_quads_enhanced(GfxDevice* device, uint32_t prim, uint32_t first, int32_t prims) {
    native_draw_quads(uint64_t(device), prim, first, prims, uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e1840, draw_quads_enhanced);

D1_GAME_ABI void draw_inline_enhanced(GfxDevice* device, uint32_t prim, int32_t prims, const void* data, int32_t stride) {
    native_draw_inline(uint64_t(device), prim, prims, data, stride, uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e1960, draw_inline_enhanced);

D1_GAME_ABI void clear_enhanced(GfxDevice* device, uint32_t mask) {
    // The native clear of the targets, then the faithful clear for the device state it leaves (its built-in
    // passes restore the targets and forget the bound shaders; their console writes are no-ops).
    NativeClearValues v{{device->clear_color[0], device->clear_color[1], device->clear_color[2], device->clear_color[3]},
                        device->flag_24 ? device->clear_depth : image_global<float>(0x0165feb4) - device->clear_depth,
                        device->clear_stencil, device->stencil_write_mask};
    native_clear(uint64_t(device), mask, v);
    clear(device, mask);
    push_ctx(device);
}
D1_ENHANCED(007e2a00, clear_enhanced);

D1_GAME_ABI void* alloc_constant_buffer_enhanced(GfxDevice* device, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return reinterpret_cast<void*>(native_alloc_constants(uint64_t(device), stage, slot, bytes));
}
D1_ENHANCED(007df630, alloc_constant_buffer_enhanced);

// The faithful setter, with the buffer handed to the native context in place of the V#s it builds (P0069).
D1_GAME_ABI void set_vertex_stream_enhanced(GfxDevice* device, uint32_t handle, uint16_t stream, uint32_t offset,
                                            int32_t vertices) {
    if (handle == 0xFFFFFFFF) return;
    if (device->stream_handle[stream] == handle && device->stream_offset[stream] == offset) return;
    const VertexLayout* layout = device->layout;
    if (layout == nullptr) return;
    const uint32_t stride = layout->stride[stream];
    if (stride == 0) return;
    const auto* vb = reinterpret_cast<const VertexBufferData*>(tag_data(int32_t(handle)));
    int32_t n = vb->vertices;
    if (offset != 0) {
        n = vertices;
        if (vertices == 0) n = vb->vertices - int32_t(offset / stride);
    }
    native_vertex_stream(uint64_t(device), stream, handle, vb, offset, uint32_t(n));  // P0069
    device->stream_handle[stream] = handle;
    device->stream_offset[stream] = offset;
}
D1_ENHANCED(007dec20, set_vertex_stream_enhanced);

// The faithful setter, with the buffer handed to the native context in place of the index packets (P0069).
D1_GAME_ABI void set_index_buffer_enhanced(GfxDevice* device, uint32_t handle) {
    if (device->index_handle == handle) return;
    device->index_handle = handle;
    // (-1, none, names no buffer: the original resolves it anyway, to whatever the table's last block holds)
    const auto* ib = handle == 0xFFFFFFFF ? nullptr : reinterpret_cast<const IndexBufferData*>(tag_data(int32_t(handle)));
    device->index_buffer = ib;
    native_index_buffer(uint64_t(device), handle, ib);  // P0069
}
D1_ENHANCED(007dee30, set_index_buffer_enhanced);

D1_GAME_ABI void compute_copy_enhanced(GfxDevice* device, const void* source, int32_t sx, int32_t sy, int32_t w, int32_t h,
                                       const void* dest, int32_t dx, int32_t dy) {
    native_compute_copy(uint64_t(device), source, sx, sy, w, h, dest, dx, dy);
}
D1_ENHANCED(007e05c0, compute_copy_enhanced);

// ---- P0026: the device's state setters and built-in passes without the console context ----
// Each keeps the device state the faithful function leaves (the caches and register words the native
// renderer reads) and makes none of its console context calls (the Gnm calls d1-native stubbed out).
namespace {
const void* dummy_pointer() { return image_global<const void*>(0x01a1f4b8); }
// An engine texture is valid when it carries its native texture; only one still described by a T#
// (packaged assets' converted T#s, render-target T#s) is asked the PS4 question, the T# type field.
bool texture_valid(const void* t) {
    return native_engine_texture_described(t) || game_function<D1_GAME_ABI bool(const void*)>(0x00f84710)(t);
}
void unbind_cbs(GfxDevice* device, uint32_t stage, uint32_t slot) { native_bind_constants(uint64_t(device), stage, slot, nullptr, 0); }
void* alloc(GfxDevice* device, uint32_t bytes, int32_t align) {  // (the native constant allocation)
    return native_alloc_constants_raw(uint64_t(device), bytes, uint32_t(align));
}
}  // namespace

D1_GAME_ABI void set_ps_enhanced(GfxDevice* device, const void* ps) { device->ps = ps, native_ctx_shaders(uint64_t(device), device->vs, ps); }
D1_ENHANCED(007de7b0, set_ps_enhanced);
D1_GAME_ABI void set_vs_enhanced(GfxDevice* device, const VsWrapper* vs) { device->vs = vs, native_ctx_shaders(uint64_t(device), vs, device->ps); }
D1_ENHANCED(007de800, set_vs_enhanced);

D1_GAME_ABI void set_texture_enhanced(GfxDevice* device, int32_t api_stage, uint32_t slot, const void* t) {
    static constexpr int32_t kGnmStage[8] = {-1, 1, 2, 3, 5, 0, 6, 4};
    if (api_stage < 1 || api_stage > 7) return;
    const int32_t stage = kGnmStage[api_stage];
    if (t == nullptr) t = dummy_pointer();
    if (t == device->textures[stage][slot]) return;
    device->textures[stage][slot] = texture_valid(t) ? t : dummy_pointer();
    native_ctx_texture(uint64_t(device), uint32_t(stage), slot, device->textures[stage][slot]);
}
D1_ENHANCED(007def20, set_texture_enhanced);

D1_GAME_ABI void set_texture_gnm_stage_enhanced(GfxDevice* device, uint32_t stage, uint32_t slot, const void* t) {
    if (t == nullptr) t = dummy_pointer();
    if (t == device->textures[stage][slot]) return;
    device->textures[stage][slot] = texture_valid(t) ? t : dummy_pointer();
    native_ctx_texture(uint64_t(device), stage, slot, device->textures[stage][slot]);
}
D1_ENHANCED(007de8c0, set_texture_gnm_stage_enhanced);

D1_GAME_ABI void set_ps_texture_enhanced(GfxDevice* device, uint32_t slot, const void* t) {
    set_texture_gnm_stage_enhanced(device, 1, slot, t);
}
D1_ENHANCED(007df310, set_ps_texture_enhanced);

D1_GAME_ABI void set_ps_texture_from_tag_enhanced(GfxDevice* device, uint32_t slot, uint32_t handle) {
    // (the tag resolved as the faithful function does: through the engine's handle table)
    const int32_t hi = int32_t(handle) >> 13;
    const uint64_t block = uint64_t((uint32_t(hi) >> 18 | 0x3FF) & uint32_t(hi)) << 6;
    const uint8_t* table = *image_global<const uint8_t* const*>(0x01a238a0);
    const uint8_t* base;
    int32_t size, mask;
    std::memcpy(&base, table + block + 0x10, 8);
    std::memcpy(&size, table + block + 0x30, 4);
    std::memcpy(&mask, table + block + 0x34, 4);
    const uint64_t at = uint64_t(uint32_t((handle & 0x1FFF) * uint32_t(size)));
    uint64_t gen;
    std::memcpy(&gen, base + at + 8, 8);
    const void* t = game_function<D1_GAME_ABI const void*(const uint8_t*)>(0x00057f80)(base + at - (uint64_t(int64_t(mask)) & gen));
    set_texture_gnm_stage_enhanced(device, 1, slot, t);
}
D1_ENHANCED(007df250, set_ps_texture_from_tag_enhanced);

D1_GAME_ABI void set_ps_texture_null_enhanced(GfxDevice* device, uint32_t slot) {
    if (device->textures[1][slot] == dummy_pointer()) return;  // (B0014 kept)
    device->textures[1][slot] = &image_global<uint8_t>(0x026df2b4);
    native_ctx_texture(uint64_t(device), 1, slot, device->textures[1][slot]);
}
D1_ENHANCED(007e1110, set_ps_texture_null_enhanced);

namespace {
void samplers_enhanced(GfxDevice* device, uint32_t stage, uint16_t first, uint32_t count, const uint8_t* p) {
    uint16_t slot = first;
    for (uint16_t n = uint16_t(count); n != 0; --n, ++p, ++slot) {
        device->samplers[stage][slot] = p;  // (B0013 kept)
        native_ctx_sampler(uint64_t(device), stage, slot, p);
    }
}
}  // namespace
D1_GAME_ABI void set_samplers_ps_enhanced(GfxDevice* d, uint16_t f, uint32_t n, const void* s) { samplers_enhanced(d, 1, f, n, static_cast<const uint8_t*>(s)); }
D1_ENHANCED(007df420, set_samplers_ps_enhanced);
D1_GAME_ABI void set_samplers_vs_enhanced(GfxDevice* d, uint16_t f, uint32_t n, const void* s) { samplers_enhanced(d, 2, f, n, static_cast<const uint8_t*>(s)); }
D1_ENHANCED(007df4b0, set_samplers_vs_enhanced);
D1_GAME_ABI void set_samplers_es_enhanced(GfxDevice* d, uint16_t f, uint32_t n, const void* s) { samplers_enhanced(d, 4, f, n, static_cast<const uint8_t*>(s)); }
D1_ENHANCED(007df540, set_samplers_es_enhanced);
D1_GAME_ABI void set_samplers_gs_enhanced(GfxDevice* d, uint16_t f, uint32_t n, const void* s) { samplers_enhanced(d, 3, f, n, static_cast<const uint8_t*>(s)); }
D1_ENHANCED(007df5c0, set_samplers_gs_enhanced);

D1_GAME_ABI void set_blend_preset_enhanced(GfxDevice* device, uint32_t preset) {
    if (device->blend_preset == preset) return;
    // (the faithful function packs the preset into CB_BLEND0_CONTROL; the PC keeps it as Vulkan state)
    fixed::blend(fixed_state(device->state_25d0), &image_global<uint8_t>(0x015d16c0) + uint64_t(preset) * 0x24);
    device->blend_preset = preset;
    push_fixed(device);
}
D1_ENHANCED(007de4a0, set_blend_preset_enhanced);

D1_GAME_ABI void set_depth_preset_enhanced(GfxDevice* device, uint32_t preset) {
    if (device->depth_preset == preset) return;
    // (the faithful function packs the polygon mode and cull mode into PA_SU_SC_MODE_CNTL and the clear
    // disables into DB_RENDER_CONTROL; the PC keeps the cull mode as Vulkan state. The PC's draws are
    // filled and its clears are explicit calls, so neither the polygon mode nor the clear disables has
    // anything to drive.)
    fixed::raster(fixed_state(device->state_25d0), &image_global<uint8_t>(0x015d2390) + uint64_t(preset) * 0x10);
    device->depth_preset = preset;
    push_fixed(device);
}
D1_ENHANCED(007de590, set_depth_preset_enhanced);

D1_GAME_ABI void set_poly_offset_preset_enhanced(GfxDevice* device, uint32_t preset) {
    if (device->poly_offset_preset == preset || device->context == nullptr) return;
    const uint8_t* row = &image_global<uint8_t>(0x015d2420) + uint64_t(preset) * 0xC;
    float units;
    std::memcpy(&units, row + 4, 4);
    fixed::poly_offset(fixed_state(device->state_25d0), (units + units) != 0.0f);
    device->poly_offset_preset = preset;
    push_fixed(device);
    native_ctx_raster(uint64_t(device), preset);
}
D1_ENHANCED(007de640, set_poly_offset_preset_enhanced);

D1_GAME_ABI void set_depth_bounds_enhanced(GfxDevice* device, uint8_t on, float lo, float hi) {
    if (device->depth_bounds_on == on) return;
    if (device->depth_bounds[0] == lo && device->depth_bounds[1] == hi) return;  // (B0010 kept)
    fixed::depth_bounds(fixed_state(device->state_25d0), on);
    device->depth_bounds_on = on;
    device->depth_bounds[0] = lo;
    device->depth_bounds[1] = hi;
    push_fixed(device);
}
D1_ENHANCED(007de710, set_depth_bounds_enhanced);

D1_GAME_ABI void set_primitive_setup_enhanced(GfxDevice* device, uint32_t mode) { device->state_25f0 = mode; }
D1_ENHANCED(007de860, set_primitive_setup_enhanced);

namespace {
const uint8_t* stencil_state(GfxDevice* device, uint32_t preset) {
    if (device->state_25b0 == 1) {
        uint32_t k;
        std::memcpy(&k, &image_global<uint8_t>(0x018ded80) + uint64_t(preset) * 4, 4);
        return image_global<const uint8_t*>(0x01a1f4c0) + uint64_t(k) * 0x28;
    }
    return &image_global<uint8_t>(0x015d1e38);
}
void apply_stencil(GfxDevice* device, const uint8_t* st, bool ref_from_state, uint8_t ref) {
    // (the faithful function packs the row into DB_DEPTH_CONTROL, DB_STENCIL_CONTROL and DB_STENCILREFMASK;
    // the PC keeps Vulkan stencil state and the reference and masks a draw sets)
    fixed::stencil(fixed_state(device->state_25d0), st, ref_from_state, ref);
    push_fixed(device);
}
}  // namespace

D1_GAME_ABI void set_stencil_preset_enhanced(GfxDevice* device, uint32_t preset, uint8_t ref) {
    uint32_t row_index;
    std::memcpy(&row_index, &image_global<uint8_t>(0x018dec70) + uint64_t(preset) * 4, 4);
    const uint8_t* row = &image_global<uint8_t>(device->flag_24 != 0 ? 0x015d1cd0 : 0x015d1d70) + uint64_t(row_index) * 0xC;
    const uint8_t* st = stencil_state(device, preset);
    fixed::depth(fixed_state(device->state_25d0), row);
    apply_stencil(device, st, true, ref);
    device->stencil_preset = preset;
}
D1_ENHANCED(007e0de0, set_stencil_preset_enhanced);

D1_GAME_ABI void set_stencil_enhanced(GfxDevice* device, uint32_t preset) {
    if (device->stencil_preset == preset || device->context == nullptr) return;
    set_stencil_preset_enhanced(device, preset, uint8_t(device->stencil_ref));
}
D1_ENHANCED(007e0f70, set_stencil_enhanced);

D1_GAME_ABI void set_stencil_ref_enhanced(GfxDevice* device, uint32_t ref) {
    if (device->context == nullptr || device->stencil_ref == ref) return;
    apply_stencil(device, stencil_state(device, device->stencil_preset), false, uint8_t(ref));
    device->stencil_ref = ref;
}
D1_ENHANCED(007e0f90, set_stencil_ref_enhanced);

D1_GAME_ABI void set_index_reset_enhanced(GfxDevice* device, uint8_t on) {
    if (device->context != nullptr) device->index_reset = on;
}
D1_ENHANCED(007e2a80, set_index_reset_enhanced);

D1_GAME_ABI void set_viewport_scissor_enhanced(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin,
                                               float zmax) {
    device->viewport_xywh[0] = x, device->viewport_xywh[1] = y, device->viewport_xywh[2] = w, device->viewport_xywh[3] = h;
    device->viewport_z[0] = zmin, device->viewport_z[1] = zmax;
    device->scissor[0] = x, device->scissor[1] = y, device->scissor[2] = w, device->scissor[3] = h;
    native_ctx_viewport(uint64_t(device), device->viewport_xywh, zmin, zmax);
}
D1_ENHANCED(007dfac0, set_viewport_scissor_enhanced);

D1_GAME_ABI void set_viewport_enhanced(GfxDevice* device, uint32_t x, uint32_t y, uint32_t w, uint32_t h, float zmin, float zmax) {
    device->viewport_xywh[0] = x, device->viewport_xywh[1] = y, device->viewport_xywh[2] = w, device->viewport_xywh[3] = h;
    device->viewport_z[0] = zmin, device->viewport_z[1] = zmax;
    native_ctx_viewport(uint64_t(device), device->viewport_xywh, zmin, zmax);
}
D1_ENHANCED(007de370, set_viewport_enhanced);

D1_GAME_ABI void reset_device_state_enhanced(GfxDevice* device, uint8_t full) {
    const auto none = reinterpret_cast<const void*>(uintptr_t(1));
    device->vs = reinterpret_cast<const VsWrapper*>(none);
    device->shader_1d20 = device->shader_1d38 = device->shader_1d40 = device->shader_1d50 = none;
    device->ps = none;
    device->cache_1d48 = 1;
    device->layout = nullptr;
    for (int i = 0; i < 32; i++) device->stream_handle[i] = 0xFFFFFFFF, device->stream_offset[i] = 0;
    std::memset(device->textures, 0, 0x700);
    device->index_handle = 0xFFFFFFFF;
    device->index_buffer = nullptr;
    device->state_25a8 = 0x0FFFFFFF;
    device->blend_preset = 0;
    device->depth_bounds[0] = 0.0f;
    device->depth_bounds_on = 0;
    device->poly_offset_preset = 0;
    device->depth_preset = 0;
    device->depth_bounds[1] = 1.0f;
    device->state_25f0 = 0;
    if (full != 0) {
        fixed::reset(fixed_state(device->state_25d0));  // (the faithful register words' reset values)
        device->stencil_preset = 0;
        device->stencil_ref = 0xFFFFFFFF;
    }
    device->index_reset = 0;
    // (blend_preset is 0 again: the colour write mask is preset 0's, as the console's draws read it from
    // the preset table at the draw)
    fixed_state(device->state_25d0).write_mask = fixed::u32(&image_global<uint8_t>(0x015d16c0), 0x20);
    if (device->context != nullptr) unbind_cbs(device, 2, 0);  // (VS constants slot 0, natively)
    push_ctx(device);
}
D1_ENHANCED(007dc270, reset_device_state_enhanced);

D1_GAME_ABI void dispatch_enhanced(GfxDevice* device, const void*, uint32_t, uint32_t, uint32_t, int32_t) {
    device->cache_1d48 = 0;
}
D1_ENHANCED(007e0780, dispatch_enhanced);

D1_GAME_ABI void draw_fullscreen_enhanced(float u, float v, GfxDevice* device, int32_t w, int32_t h) {
    // The faithful function's state and constants, then its draw (a rect list of three vertices) made
    // natively; the console context calls around it (prim type, pre/post draw) are not needed.
    device->vs = device->globals->fullscreen_vs;
    device->ps = device->globals->fullscreen_ps;
    native_ctx_shaders(uint64_t(device), device->vs, device->ps);
    if (auto* cb = static_cast<float*>(alloc(device, 0x10, 4))) {
        const float one = image_global<float>(0x0165feb8);
        cb[0] = one / float(w);
        cb[1] = one / float(h);
        cb[2] = u;
        cb[3] = v;
        // (The faithful function binds them through a V# kept in the globals, +0x13300, covering 0xA0 bytes
        // from the 0x10 it allocates; nothing else reads that V#. The same range, bound natively.)
        native_bind_constants(uint64_t(device), 2, 0, cb, 0xA0);
    }
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t)>(0x007de4a0)(device, 1);
    if (device->depth_preset != 1) {
        auto& fs = fixed_state(device->state_25d0);  // (fill, no culling, clears allowed)
        fs.set(NativeFixedState::CullFront, false), fs.set(NativeFixedState::CullBack, false);
        device->depth_preset = 1;
        push_fixed(device);
    }
    if (device->flag_26 == 0) return;
    native_draw_fullscreen(uint64_t(device), uint64_t(__builtin_return_address(0)));
}
D1_ENHANCED(007e2cb0, draw_fullscreen_enhanced);

// The device's VS constant block bound natively: the same 0xA0 bytes, no V# (nothing else reads +0x25f4).
D1_GAME_ABI void bind_vs_constant_block_enhanced(GfxDevice* device) {
    auto* cb = static_cast<uint8_t*>(alloc(device, 0xA0, 4));
    if (cb == nullptr) return;
    std::memcpy(cb, device->vs_constants, 0xA0);
    native_bind_constants(uint64_t(device), 2, 0, cb, 0xA0);
}
D1_ENHANCED(007e2b50, bind_vs_constant_block_enhanced);

D1_GAME_ABI void clear_color_targets_enhanced(Color4, GfxDevice* device, uint32_t mask) {
    if (game_function<D1_GAME_ABI uint32_t(GfxDevice*, uint32_t)>(0x007e2200)(device, mask & 0x3C) == 0) return;
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);  // restore_viewport_and_targets
    unbind_cbs(device, 1, 0);
    push_ctx(device);
}
D1_ENHANCED(007e2480, clear_color_targets_enhanced);

D1_GAME_ABI void clear_depth_stencil_enhanced(float, GfxDevice* device, uint32_t, uint8_t) {
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    native_ctx_shaders(uint64_t(device), device->vs, device->ps);
}
D1_ENHANCED(007e2760, clear_depth_stencil_enhanced);

D1_GAME_ABI void clear_depth_by_draw_enhanced(GfxDevice* device, const DepthTargetRegs* target) {
    if (!game_function<D1_GAME_ABI bool(const DepthTargetRegs*)>(0x00f7e4c0)(target)) return;
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
        device, device->viewport_xywh[0], device->viewport_xywh[1], device->viewport_xywh[2], device->viewport_xywh[3],
        device->viewport_z[0], device->viewport_z[1]);
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    native_ctx_shaders(uint64_t(device), device->vs, device->ps);
}
D1_ENHANCED(007df850, clear_depth_by_draw_enhanced);

D1_GAME_ABI bool decompress_target_enhanced(GfxDevice* device, const RenderTargetRegs* target, uint32_t) {
    if (!game_function<D1_GAME_ABI bool(const RenderTargetRegs*)>(0x00f82b70)(target)) return false;
    game_function<D1_GAME_ABI void(GfxDevice*, const RenderTargetRegs*)>(0x007e0240)(device, target);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);
    return true;
}
D1_ENHANCED(007e2000, decompress_target_enhanced);

D1_GAME_ABI void copy_texture_enhanced(GfxDevice* device, const void*, const RenderTargetRegs* target) {
    game_function<D1_GAME_ABI void(GfxDevice*, const RenderTargetRegs*)>(0x007e0240)(device, target);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);
}
D1_ENHANCED(007e0040, copy_texture_enhanced);

D1_GAME_ABI void resolve_depth_enhanced(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs*) {
    // (the source depth made readable, P0035; named by its record's fill: copy_depth's callers 00818ae0
    // and 00818ca0 pass a record's own depth block, P0062)
    const auto* rec = reinterpret_cast<const RenderTargetRecord*>(reinterpret_cast<const uint8_t*>(source) - offsetof(RenderTargetRecord, depth_target));
    native_gpu_flush_targets(uint64_t(device), nullptr, nullptr, 0, native_render_target_fill(*reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(rec) + 0x14)));
    game_function<D1_GAME_ABI void(GfxDevice*, const void*)>(0x007e0240)(device, nullptr);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);
}
D1_ENHANCED(007e08a0, resolve_depth_enhanced);

D1_GAME_ABI void copy_depth_enhanced(GfxDevice* device, const DepthTargetRegs* source, const DepthTargetRegs* dest) {
    auto clear_by_draw = game_function<D1_GAME_ABI void(GfxDevice*, const DepthTargetRegs*)>(0x007df850);
    clear_by_draw(device, source);
    game_function<D1_GAME_ABI void(GfxDevice*, const void*)>(0x007e0240)(device, nullptr);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e0430)(device);
    auto stencil_addr = game_function<D1_GAME_ABI uint32_t(const DepthTargetRegs*)>(0x00079280);
    if (stencil_addr(source) != 0 && stencil_addr(dest) != 0)
        game_function<D1_GAME_ABI void(GfxDevice*, const DepthTargetRegs*, const DepthTargetRegs*)>(0x007e08a0)(device, source, dest);
    clear_by_draw(device, dest);
    device->vs = reinterpret_cast<const VsWrapper*>(uintptr_t(1));
    device->ps = reinterpret_cast<const void*>(uintptr_t(1));
    native_ctx_shaders(uint64_t(device), device->vs, device->ps);
}
D1_ENHANCED(007e0ae0, copy_depth_enhanced);

// The console's label, wait and cache flush: natively a barrier in the context's stream (P0031).
D1_GAME_ABI void gpu_flush_wait_enhanced(GfxDevice* device) { native_gpu_sync(uint64_t(device)); }
D1_ENHANCED(007e03a0, gpu_flush_wait_enhanced);

// The targets' cache flush so they can be read as textures: a barrier on each enabled target's image (P0035).
D1_GAME_ABI void flush_render_targets_enhanced(GfxDevice* device, const RenderTargetSet* set) {
    const void* colour[4] = {};
    for (uint32_t i = 0; i < 4; i++)
        if (set->enabled[i] == 1) colour[i] = &set->targets[i];
    native_gpu_flush_targets(uint64_t(device), colour, set->target_flags, 4, ~0u);  // (the targets' fills)
}
D1_ENHANCED(007df6e0, flush_render_targets_enhanced);

D1_GAME_ABI void unbind_texture_everywhere_enhanced(GfxDevice* device, const void* texture) {
    const void* dummy = &image_global<uint8_t>(0x026df2b4);
    for (auto& stage : device->textures)
        for (auto& t : stage)
            if (t == texture && t != dummy) t = dummy;
    native_ctx_resources(uint64_t(device), device->textures, device->samplers);
}
D1_ENHANCED(007e1510, unbind_texture_everywhere_enhanced);

D1_GAME_ABI void occlusion_begin_enhanced(GfxDevice* device, OcclusionQuery* const* query) {
    OcclusionQuery* q = *query;
    if (q->busy != 0 || device->context == nullptr) return;
    for (int i = 0; i < 16; i++) q->counters[i] = 0;
    native_occlusion_counters(uint64_t(device), false, q->counters);
}
D1_ENHANCED(007e12c0, occlusion_begin_enhanced);

D1_GAME_ABI void occlusion_end_enhanced(GfxDevice* device, OcclusionQuery* const* query) {
    OcclusionQuery* q = *query;
    if (q->busy != 0 || device->context == nullptr) return;
    native_occlusion_counters(uint64_t(device), true, q->counters);
}
D1_ENHANCED(007e1390, occlusion_end_enhanced);

// Predication (P0039): the query's result decides whether the draws between run, natively.
D1_GAME_ABI void predicate_begin_enhanced(GfxDevice* device, OcclusionQuery* const* query) {
    OcclusionQuery* q = *query;
    if (q->busy != 0) return;
    native_predicate_begin(uint64_t(device), q->counters, true);
}
D1_ENHANCED(007e14b0, predicate_begin_enhanced);
D1_GAME_ABI void predicate_end_enhanced(GfxDevice* device, OcclusionQuery* const* query) {
    if ((*query)->busy != 0) return;
    native_predicate_end(uint64_t(device));
}
D1_ENHANCED(007e14d0, predicate_end_enhanced);

D1_GAME_ABI void set_fast_clear_color_enhanced(Color4, GfxDevice*, uint32_t, uint32_t) {}  // (console only)
D1_ENHANCED(007e1b60, set_fast_clear_color_enhanced);

D1_GAME_ABI void clear_by_compute_enhanced(GfxDevice* device, void*, uint32_t, const void*, uint32_t) {
    device->cache_1d48 = 0;  // (as its dispatch leaves it)
    unbind_cbs(device, 0, 0);
}
D1_ENHANCED(007e1d10, clear_by_compute_enhanced);

D1_GAME_ABI bool fast_clear_target_enhanced(Color4, GfxDevice* device, const RenderTargetRegs* target, uint32_t) {
    if (!game_function<D1_GAME_ABI bool(const RenderTargetRegs*)>(0x00f82b70)(target)) return false;
    game_function<D1_GAME_ABI void(GfxDevice*, void*, uint32_t, const void*, uint32_t)>(0x007e1d10)(device, nullptr, 0, nullptr, 0);
    return true;
}
D1_ENHANCED(007e1ea0, fast_clear_target_enhanced);

D1_GAME_ABI void device_frame_reset_enhanced(GfxDevice* device) {
    // The faithful reset without the console context's: Gnmx's context reset (00f8ede0: command-buffer cursors,
    // the constant engine and its null shader binds) and the constant-engine ring rewind (00f84db0, 00f7e5e0)
    // reset console state nothing reads any more. Then the device's cached state, as the faithful function.
    game_function<D1_GAME_ABI void(GfxDevice*, uint8_t)>(0x007dc270)(device, 1);
}
D1_ENHANCED(007dcaf0, device_frame_reset_enhanced);

D1_GAME_ABI bool device_frame_begin_enhanced(GfxDevice* device) {
    // The faithful flip-sample update (through the presenter's flip status, as device_submit_queued_enhanced).
    const NativeFlipCompletion fs = native_flip_completion();
    GfxGlobals* g = device->globals;
    const int64_t n = g->sample_count;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (fs.arg >= 0) {
        const int start = sample_index(n);
        bool found = false;
        int i = start;
        do {
            FlipSample& sm = g->samples[i];
            if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                sm.flip_tsc = fs.tsc;
                sm.gc_queue = fs.queue_count;
                sm.flip_pending = fs.pending_count;
            }
            i = (i + 1) % 8;
        } while (i != start && !found);
    }
    g->next_record = 0;
    g->ring_count = 0;
    g->buffer_state[g->display_buffer] = 0;
    g->threaded = 0;
    g->queued = 0;
    game_function<D1_GAME_ABI CmdListRecord*(GfxDevice*)>(0x007dcce0)(device);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007dcaf0)(device);  // device_frame_reset (inlined in the original)
    return true;
}
D1_ENHANCED(007dcb50, device_frame_begin_enhanced);

D1_GAME_ABI bool present_prepare_enhanced(GfxDevice* device, const uint16_t* resolution) {
    game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dcb50)(device);
    game_function<D1_GAME_ABI void(GfxDevice*, uint32_t, uint32_t, uint32_t, uint32_t, float, float)>(0x007dfac0)(
        device, 0, 0, device->display_width, device->display_height, 0.0f, image_global<float>(0x0165fef0));
    const auto* current = game_function<D1_GAME_ABI const uint16_t*(uint32_t)>(0x00818ec0)(1);
    if (resolution[0] != current[0] || resolution[1] != current[1]) {
        game_function<D1_GAME_ABI void()>(0x00818240)();
        uint32_t lo;
        std::memcpy(&lo, resolution, 4);
        game_function<D1_GAME_ABI void(uint64_t)>(0x00818250)(uint64_t(resolution[2]) << 32 | lo);
        game_function<D1_GAME_ABI void()>(0x00818300)();
    }
    game_function<D1_GAME_ABI void(const RenderTargetRegs*)>(0x00818e20)(&device->display_targets[device->globals->display_buffer]);
    native_display_record(device->globals->display_buffer, device->display_width, device->display_height);  // (P0061)
    return true;
}
D1_ENHANCED(007e5590, present_prepare_enhanced);

D1_GAME_ABI bool device_submit_queued_enhanced(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    if (g->threaded) {
        game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2c60)(g->lock, 0);
        g = device->globals;
    }
    const NativeFlipCompletion fs = native_flip_completion();  // P0023: the presenter's flip status
    if (fs.arg >= 0) {
        const int start = sample_index(g->sample_count);
        bool found = false;
        int i = start;
        do {
            FlipSample& sm = g->samples[i];
            if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                sm.flip_tsc = fs.tsc;
                sm.gc_queue = fs.queue_count;
                sm.flip_pending = fs.pending_count;
            }
            i = (i + 1) % 8;
        } while (i != start && !found);
    }
    g = device->globals;
    uint32_t tail = g->ring_tail;
    while (tail - g->ring_head > 0x80000000u) {
        CmdListRecord* r = g->ring[tail & 0x3F];
        g = device->globals;
        if (r->ready == 0) break;
        g->ring[tail & 0x3F] = nullptr;
        ++device->globals->ring_tail;
        // P0087: the frame is ready. The GPU has to finish the one before first (what it read is written again
        // next); the faithful loop runs other jobs or sleeps 300 us between two looks, this one is woken.
        frame_latency::ready();
        for (;;) {
            const uint64_t seen = native_gpu_finished();
            g = device->globals;
            if (int32_t(*image_global<volatile uint32_t*>(0x026e4860) - g->prev_label) >= 0) break;
            if (!game_function<D1_GAME_ABI bool()>(0x000fb860)()) native_wait_gpu_finished(seen, 1000);
        }
        // P0023: the record's native list goes to the GPU queue (the presenter never refuses a flip, so
        // the faithful resubmission of a refused one has nothing to do).
        if (!r->final_close) {
            native_queue_submit(native_device_capture_record(uint64_t(r)), false, -1, 0);
        } else {
            const uint64_t now = game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
            const int64_t n = __atomic_fetch_add(&g->sample_count, 1, __ATOMIC_SEQ_CST);
            const int64_t arg = __atomic_fetch_add(&g->flip_count, 1, __ATOMIC_SEQ_CST);
            FlipSample& sm = g->samples[sample_index(n)];
            sm = FlipSample{};
            sm.arg = arg + 1;
            sm.submit_tsc = now;
            g = device->globals;
            const int start = sample_index(g->sample_count);
            int i = start;
            do {
                const FlipSample& s2 = g->samples[i];
                if (s2.flip_tsc != 0) {
                    const int64_t a = s2.arg;
                    if (g->last_arg < a || (a < 1000 && g->last_arg > 1000000)) {
                        const uint64_t submitted = s2.submit_tsc;
                        const int64_t freq = game_function<D1_GAME_ABI int64_t()>(0x00068ea0)();
                        if (g->flip_rate == 0) g->flip_rate = 1;
                        else if (image_global<double>(0x0165fe38) < double(uint64_t(s2.flip_tsc - submitted)) / double(freq)) {
                            g->flip_rate = 0;
                            game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
                        }
                        g->last_flip_tsc = s2.flip_tsc;
                        g->last_arg = a;
                    }
                }
                i = (i + 1) % 8;
            } while (i != start);
            native_flip_rate_hint(g->flip_rate);  // P0023
            frame_latency::handed_over();         // P0087
            native_queue_submit(native_device_capture_record(uint64_t(r)), true, device->globals->display_buffer, arg + 1);
        }
        g = device->globals;
        tail = g->ring_tail;
    }
    if (g->threaded) game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2dc0)(g->lock, 0);
    return true;
}
D1_ENHANCED(007dd060, device_submit_queued_enhanced);

// The flip wait on the native presenter (P0040): the faithful wait for one event on the flip queue (the
// GPU's end-of-pipe or a flip) and the flip-sample update from the presenter's status, without the
// console's event queue; while 3 or more flips are queued it waits for the next flip instead of
// sleeping a microsecond and polling again.
D1_GAME_ABI void wait_for_flip_enhanced(GfxDevice* device) {
    if (device->flips_started == 0) return;
    native_wait_display_event();
    for (;;) {
        const NativeFlipCompletion fs = native_flip_completion();
        GfxGlobals* g = device->globals;
        const int32_t low = int32_t(g->sample_count);
        const int32_t adjust = int32_t(uint32_t(uint64_t(g->sample_count >> 63)) >> 29);
        const int start = low - int32_t((uint32_t(adjust) + uint32_t(low)) & 0xFFFFFFF8u);
        if (fs.arg >= 0) {
            bool found = false;
            int i = start;
            do {
                FlipSample& sm = g->samples[i];
                if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                    sm.flip_tsc = fs.tsc;
                    sm.gc_queue = fs.queue_count;
                    sm.flip_pending = fs.pending_count;
                }
                const int next = i + 1;
                i = next - int32_t((uint32_t(next) + (uint32_t(next >> 31) >> 29)) & 0xFFFFFFF8u);
            } while (i != start && !found);
        }
        if (fs.queue_count < 3) break;
        native_wait_next_flip(fs.tsc);
    }
}
D1_ENHANCED(007e5450, wait_for_flip_enhanced);

// The frame's end (P0040): the faithful buffer rotation and flags; the driver's submit-done and the
// system splash screen have nothing to do natively (the presenter's window has no splash).
D1_GAME_ABI bool frame_submit_done_enhanced(GfxDevice* device) {
    const uint32_t next = uint32_t(device->globals->display_buffer) + 1;
    device->globals->display_buffer = int32_t(next - (next / 3) * 3);
    if (device->flips_started == 0 && device->globals->display_buffer == 0) device->flips_started = 1;
    device->splash_pending = 0;
    device->globals->shown_buffer = device->globals->display_buffer;
    game_function<D1_GAME_ABI void()>(0x0092bae0)();
    return true;
}
D1_ENHANCED(007e56c0, frame_submit_done_enhanced);

// The device's shutdown on the native presenter (P0041): it waits until every frame submitted for flipping
// has been shown, as the faithful wait on the flip queue does, and closes no video-out port (the presenter
// owns the window and its swapchain); then the faithful release and flags.
D1_GAME_ABI bool gfx_shutdown_enhanced(GfxDevice* device) {
    native_wait_flips_done();
    game_function<D1_GAME_ABI void(uint16_t)>(0x000b0850)(device->display_handle);
    __atomic_exchange_n(&device->state_14, 0u, __ATOMIC_SEQ_CST);
    __atomic_exchange_n(&device->state_10, 1u, __ATOMIC_SEQ_CST);
    return true;
}
D1_ENHANCED(007e5330, gfx_shutdown_enhanced);

// The device's setup on the native presenter (P0042): the faithful setup (contexts, display buffers and
// their memory, the shared index list, the vertex-layout pool, clear defaults, built-in shaders) with the
// presenter in place of video out.
namespace {
template <class T>
void put(void* base, uint32_t off, T v) { std::memcpy(static_cast<uint8_t*>(base) + off, &v, sizeof v); }
template <class T>
T get(const void* base, uint32_t off) { T v; std::memcpy(&v, static_cast<const uint8_t*>(base) + off, sizeof v); return v; }
// A built-in pixel shader (the faithful function inlines 007e5120's body): a native shader (P0051).
void* load_builtin_shader(uint64_t blob) { return builtin_pixel_shader_enhanced(&image_global<uint8_t>(blob)); }
}  // namespace

D1_GAME_ABI bool gfx_device_init_enhanced(GfxDevice* device, GfxGlobals* globals) {
    image_global<GfxDevice*>(0x026e2e88) = device;
    // (the render resolution setting in place of the console's 1920x1080; the display buffers and the
    // render targets sized from the display follow it)
    native_display_size(device->display_width, device->display_height);
    device->globals = globals;
    put<uint32_t>(device, 0x28, 0);
    if (__atomic_load_n(&image_global<uint32_t>(0x026e2cdc), __ATOMIC_SEQ_CST) == 0) {  // (the ordering system, once)
        std::memset(&image_global<uint8_t>(0x026e2c08), 0, 0xD8);
        image_global<uint32_t>(0x026e2cb8) = 10;
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c08), 0ull, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c10), 0ull, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint64_t>(0x026e2c18), 0ull, __ATOMIC_SEQ_CST);
        for (uint64_t a : {0x026e2c20ull, 0x026e2cd0ull, 0x026e2cd4ull, 0x026e2cd8ull})
            __atomic_exchange_n(&image_global<uint32_t>(a), 0u, __ATOMIC_SEQ_CST);
        __atomic_exchange_n(&image_global<uint32_t>(0x026e2cdc), 1u, __ATOMIC_SEQ_CST);
    }
    put<uint64_t>(device, 0x25AC, 0x100000003ull);
    const uint32_t depth_format = game_function<D1_GAME_ABI uint32_t(uint32_t)>(0x00f7d5a0)(3);
    const uint32_t ctx_kind = game_function<D1_GAME_ABI uint32_t()>(0x00f8a990)();
    void* ctx0_dcb = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(ctx_kind, 0xE);
    void* ctx1_dcb = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(ctx_kind, 0xE);
    GfxGlobals* g = device->globals;
    g->buffer_state[0] = g->buffer_state[1] = g->buffer_state[2] = 0;
    g->last_label = 0;
    g->prev_label = 0;
    GfxGlobals* locked = device->globals;
    locked->lock = game_function<D1_GAME_ABI uint32_t(const void*)>(0x000f2bb0)(&image_global<uint8_t>(0x01947f08));
    device->globals->ring_tail = 0;
    device->globals->ring_head = 0;
    device->globals->ring_count = 0;
    std::memset(device->globals->ring, 0, sizeof device->globals->ring);
    game_function<D1_GAME_ABI void()>(0x000f6550)();
    auto context_init = game_function<D1_GAME_ABI void(GfxContext*, void*, void*, uint32_t, uint64_t, uint64_t, uint64_t, uint32_t)>(0x00f8eba0);
    context_init(&device->contexts[0], ctx0_dcb, get<void*>(globals, 0x08), get<uint32_t>(globals, 0x18), 0, 0, 0, 0);
    context_init(&device->contexts[1], ctx1_dcb, get<void*>(globals, 0x10), get<uint32_t>(globals, 0x18), 0, 0, 0, 0);
    uint32_t color_format, depth_target_format;
    auto format = game_function<D1_GAME_ABI void(uint32_t*, uint32_t, uint32_t, uint32_t)>(0x00f859b0);
    format(&color_format, 1, 0xF2E00A, 1);
    format(&depth_target_format, 4, depth_format, 1);
    const uint64_t height = device->display_height & 0xFFFF;
    const uint32_t width = device->display_width;
    alignas(8) uint8_t mode[8] = {};
    game_function<D1_GAME_ABI void(void*)>(0x007ed1c0)(mode);
    const uint64_t size = uint64_t(uint16_t(width)) | height << 16;
    game_function<D1_GAME_ABI void(GfxDevice*, uint64_t, uint64_t, uint64_t)>(0x008180f0)(
        device, uint64_t(get<uint32_t>(mode, 0)) | uint64_t(get<uint16_t>(mode, 4)) << 32, size, size);
    uint64_t buffers[3];
    for (int k = 0; k < 3; ++k) {  // (the display buffers' render targets and memory)
        RenderTargetRegs* rt = &device->display_targets[k];
        const uint32_t bytes = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t,
                                                                  uint32_t, uint32_t, uint64_t, uint64_t)>(0x00f81f80)(
            rt, device->display_width, device->display_height, 1, 0xF2E00A, color_format, 0, 0, 0, 0);
        auto* memory = game_function<D1_GAME_ABI uint8_t*(uint64_t, uint32_t)>(0x000b4a60)(bytes, 0xE);
        buffers[k] = uint64_t(memory);
        std::memset(memory, 0xFF, bytes);
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00c2e290)(rt, uint32_t(uint64_t(memory) >> 8));
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00f82aa0)(rt, 0);
        game_function<D1_GAME_ABI void(RenderTargetRegs*, uint32_t)>(0x00417af0)(rt, 0);
    }
    device->globals->display_buffer = 0;
    device->flips_started = 0;
    // (P0042) The presenter is the display: no video-out port, no flip queue (the flip wait and shutdown
    // wait on the presenter's own events), no driver end-of-pipe event. The handle is the presenter's port,
    // so the engine's "video out open" checks hold; the display buffers are registered with it directly.
    device->globals->video_out = native_display_open();
    device->globals->flip_queue = nullptr;
    device->globals->shown_buffer = 0;
    put<uint32_t>(device->globals, 0x98, 3);
    put<uint32_t>(device->globals, 0xA8, 1);
    native_flip_rate_hint(1);
    RenderTargetRegs* first = &device->display_targets[0];
    const uint32_t buffer_width = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*)>(0x00263ef0)(first);
    const uint32_t buffer_height = game_function<D1_GAME_ABI uint32_t(RenderTargetRegs*)>(0x00f82690)(first);
    const int32_t pitch_tiles = game_function<D1_GAME_ABI int32_t(RenderTargetRegs*)>(0x00f82ad0)(first);
    native_display_register_buffers(buffers, 3, buffer_width, buffer_height, uint32_t(pitch_tiles * 8 + 8));
    auto* indices = game_function<D1_GAME_ABI uint16_t*(uint64_t, uint32_t)>(0x000b4a60)(0x20000, 0xE);
    device->globals->quad_indices = indices;
    for (uint32_t i = 0; i < 0x10000; ++i) const_cast<uint16_t*>(device->globals->quad_indices)[i] = uint16_t(i);
    device->display_handle = game_function<D1_GAME_ABI uint16_t(uint32_t, uint32_t, uint32_t, uint32_t, const char*)>(0x000b0730)(
        1, 0x94, 0xA0, 0xE, &image_global<const char>(0x0165ff69));
    for (float& c : device->clear_color) c = 0.0f;
    device->clear_depth = 1.0f;
    device->flag_24 = 1;
    device->clear_stencil = 0;
    put<uint64_t>(device, 0x2C, ~0ull);  // (+0x2c..+0x33; flag_26 is +0x26: not this)
    auto vs_wrapper = game_function<D1_GAME_ABI void*(const void*)>(0x007e4fd0);
    put<void*>(device->globals, 0x20, vs_wrapper(&image_global<uint8_t>(0x018e0fb8)));
    put<void*>(device->globals, 0x28, load_builtin_shader(0x018e10c4));
    put<void*>(device->globals, 0x30, load_builtin_shader(0x018e1248));
    put<void*>(device->globals, 0x38, load_builtin_shader(0x018e1410));
    put<void*>(device->globals, 0x40, load_builtin_shader(0x018e1614));
    put<void*>(device->globals, 0x48, vs_wrapper(&image_global<uint8_t>(0x018e185c)));
    put<void*>(device->globals, 0x50, load_builtin_shader(0x018e1968));
    put<void*>(device->globals, 0x60, load_builtin_shader(0x018e1aa4));
    put<void*>(device->globals, 0x58, load_builtin_shader(0x018e1be0));
    put<void*>(device->globals, 0x68, load_builtin_shader(0x018e1d1c));
    put<void*>(device->globals, 0x78, load_builtin_shader(0x018e21fc));
    put<void*>(device->globals, 0x70, load_builtin_shader(0x018e1fcc));
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007e5220)(device);
    __atomic_exchange_n(&device->state_10, 1u, __ATOMIC_SEQ_CST);
    game_function<D1_GAME_ABI void(GfxDevice*)>(0x007dc7b0)(device);
    push_ctx(device);
    return true;
}

D1_ENHANCED(007e40a0, gfx_device_init_enhanced);

// P0062: the saved state also carries the depth target's fill reference (in the 4 bytes the original
// save leaves unwritten), so a list inheriting it names its depth target by fill, as a set binding does.
D1_GAME_ABI void device_save_state_enhanced(SavedDeviceState* saved, GfxDevice* device) {
    device_save_state(saved, device);
    saved->depth_record = device_list_depth(uint64_t(device));
}
D1_ENHANCED(007db900, device_save_state_enhanced);

// P0055: the device's default textures (white 026df294, black 026df2b4) made as the faithful function makes
// them, then made native from what it wrote: their objects carry native ids from here on, as assets' do,
// and so does every copy the engine makes of them (materials copy the black one by value).
// As the faithful function, but the white and black 256 x 256 textures are described to the native renderer and
// their texels written to the native images (P0078): no T# is built (00f83530, 00f839a0), no texture memory is
// allocated, filled or bound (000b4a60, memset, 00f841b0). The default sampler is still the faithful S#.
D1_GAME_ABI void device_default_resources_enhanced(GfxDevice* device) {
    image_global<uint8_t>(0x026df292) = 0;  // (00f848f0: sceGnmIsUserPaEnabled, a console debugging feature; none on the PC)
    uint32_t handle = 0xD1DE0001u;
    for (const auto& [texture, fill] : {std::pair{0x026df294u, 0xFF}, std::pair{0x026df2b4u, 0x00}}) {
        void* t = &image_global<uint8_t>(texture);
        std::memset(t, 0, 0x20);
        uint8_t row[0x100 * 4];
        std::memset(row, fill, sizeof row);
        if (native_engine_texture_create(t, handle++, 0xFAC00A, 0x100, 0x100, 1))
            native_engine_texture_write(t, row, 0, sizeof row, 0x100);  // (every row the same)
    }
    default_sampler_init();
    std::memset(reinterpret_cast<uint8_t*>(device) + 0x27C4, 0, 0x27EC - 0x27C4);
    std::memset(reinterpret_cast<uint8_t*>(device) + 0x27F0, 0, 0x2840 - 0x27F0);
}
D1_ENHANCED(007dc7b0, device_default_resources_enhanced);

// P0052: set_vertex_layout as the faithful function, and the layout handed to the native context.
D1_GAME_ABI void set_vertex_layout_enhanced(GfxDevice* device, const VertexLayout* layout) {
    if (layout == nullptr || device->layout == layout) return;
    device->layout = layout;
    for (int i = 0; i < 32; i++) {
        device->stream_handle[i] = 0xFFFFFFFF;
        device->stream_offset[i] = 0xFFFFFFFF;
    }
    native_ctx_layout(uint64_t(device), layout);
}
D1_ENHANCED(007deb70, set_vertex_layout_enhanced);

// P0064: a vertex layout is the native backend's (backend/vertex_layouts: the engine's header, then each
// element's vertex format converted once), made and freed here; the layout container is not used.
D1_GAME_ABI VertexLayout* vertex_layout_create_enhanced(const VertexLayout::Element* elements, int32_t count, const uint32_t* strides) {
    return static_cast<VertexLayout*>(native_vertex_layout_create(elements, count, strides));
}
D1_ENHANCED(007e5860, vertex_layout_create_enhanced);
D1_GAME_ABI void vertex_layout_destroy_enhanced(VertexLayout* layout) { native_vertex_layout_destroy(layout); }
D1_ENHANCED(007e58f0, vertex_layout_destroy_enhanced);

}  // namespace d1::engine::gfx
