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

#include <cstring>

#include "device_lists.h"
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

D1_GAME_ABI void cmdlist_begin_inherit_enhanced(GfxDevice* device, CmdListRecord* record, uint64_t unused,
                                                const SavedDeviceState* saved) {
    cmdlist_begin_inherit(device, record, unused, saved);
    // P0023: the worker's native list starts with the render view's constant buffers and pass
    device_list_begin(uint64_t(device));
    device_list_inherit(uint64_t(device), uint64_t(saved));
}
D1_ENHANCED(007dd6a0, cmdlist_begin_inherit_enhanced);

D1_GAME_ABI void cmdlist_end_enhanced(GfxDevice* device, uint64_t, int32_t kind) {
    const uint32_t need = kind == 1 ? 0x118 : 0x18;
    GfxContext* c = device->context;
    if (c->dcb_end - c->dcb_cursor < need) {
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, need, 2);
        c = device->context;
    }
    const bool flush_label = image_global<uint8_t>(0x026df291) == 0 || kind == 1;
    game_function<D1_GAME_ABI void(void*, bool, int32_t, CmdListRecord*, GfxContext*)>(0x007ef3a0)(
        &image_global<uint8_t>(kOrdering), flush_label, device->record->order_slot, device->record, c);
    if (kind == 1) {
        GfxGlobals* g = device->globals;
        g->prev_label = g->last_label;
        const uint8_t* labels = image_global<uint8_t*>(kOrdering);
        std::memcpy(&g->last_label, labels + uint64_t(uint32_t(device->record->order_slot)) * 8, 4);
        game_function<D1_GAME_ABI void(GfxContext*)>(0x00f81220)(device->context);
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
}
D1_ENHANCED(007dcec0, cmdlist_end_enhanced);

D1_GAME_ABI void cmdlist_end_worker_enhanced(GfxDevice* device) {
    // P0023: no "nothing recorded" test on the console command buffers (the work is the native list): every
    // worker list gets its end label, as a list that recorded draws did on the console.
    GfxContext* c = device->context;
    if (c->dcb_end - c->dcb_cursor < 0x18) {
        game_function<D1_GAME_ABI void(GfxContext*, uint32_t, int32_t)>(0x00f7feb0)(c, 0x18, 2);
        c = device->context;
    }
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
    device->record = nullptr;
    if (image_global<uint8_t>(0x018dcc30) != 0 && !behind) game_function<D1_GAME_ABI bool(GfxDevice*)>(0x007dd060)(device);
}
D1_ENHANCED(007de950, cmdlist_end_worker_enhanced);

// The target-binding calls: the faithful functions, then a new pass on the context's list (P0024).
D1_GAME_ABI void set_render_targets_enhanced(GfxDevice* device, const RenderTargetSet* set) {
    set_render_targets(device, set);
    device_list_new_pass(uint64_t(device));
}
D1_ENHANCED(007dfd10, set_render_targets_enhanced);

D1_GAME_ABI void bind_single_rt_enhanced(GfxDevice* device, const RenderTargetRegs* target) {
    bind_single_rt(device, target);
    device_list_new_pass(uint64_t(device));
}
D1_ENHANCED(007e0240, bind_single_rt_enhanced);

D1_GAME_ABI void restore_viewport_and_targets_enhanced(GfxDevice* device) {
    restore_viewport_and_targets(device);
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
    native_clear(uint64_t(device), mask);
    clear(device, mask);
}
D1_ENHANCED(007e2a00, clear_enhanced);

D1_GAME_ABI void* alloc_constant_buffer_enhanced(GfxDevice* device, uint32_t stage, uint32_t slot, uint32_t bytes) {
    return reinterpret_cast<void*>(native_alloc_constants(uint64_t(device), stage, slot, bytes));
}
D1_ENHANCED(007df630, alloc_constant_buffer_enhanced);

D1_GAME_ABI void set_vertex_stream_enhanced(GfxDevice* device, uint32_t handle, uint16_t stream, uint32_t offset,
                                            int32_t vertices) {
    native_set_vertex_stream(uint64_t(device), handle, stream, offset, vertices);
}
D1_ENHANCED(007dec20, set_vertex_stream_enhanced);

D1_GAME_ABI void set_index_buffer_enhanced(GfxDevice* device, uint32_t handle) {
    native_set_index_buffer(uint64_t(device), handle);
}
D1_ENHANCED(007dee30, set_index_buffer_enhanced);

D1_GAME_ABI void compute_copy_enhanced(GfxDevice* device, const void* source, int32_t sx, int32_t sy, int32_t w, int32_t h,
                                       const void* dest, int32_t dx, int32_t dy) {
    native_compute_copy(uint64_t(device), source, sx, sy, w, h, dest, dx, dy);
}
D1_ENHANCED(007e05c0, compute_copy_enhanced);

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
        while (g = device->globals, int32_t(*image_global<uint32_t*>(0x026e4860) - g->prev_label) < 0)
            if (!game_function<D1_GAME_ABI bool()>(0x000fb860)()) game_function<D1_GAME_ABI int(uint32_t)>(0x012ab3b0)(300);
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
            native_queue_submit(native_device_capture_record(uint64_t(r)), true, device->globals->display_buffer, arg + 1);
        }
        g = device->globals;
        tail = g->ring_tail;
    }
    if (g->threaded) game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2dc0)(g->lock, 0);
    return true;
}
D1_ENHANCED(007dd060, device_submit_queued_enhanced);

}  // namespace d1::engine::gfx
