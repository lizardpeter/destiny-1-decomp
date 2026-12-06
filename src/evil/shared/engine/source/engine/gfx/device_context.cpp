// cmdlist_begin (007dcce0): the device takes its next command-list record, resets it, registers it with
// the ordering system (026e4840) and starts recording on the context the globals name, with that
// context's cached state invalidated. The file path is a proposal (docs/source-tree.md); the names are
// made up (records/names.tsv).
#include "engine/gfx/device_context.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
constexpr uint64_t kOrdering = 0x026e4840;  // the ordering system the records and contexts register with
}  // namespace

D1_GAME_ABI CmdListRecord* cmdlist_begin(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    const uint32_t index = g->next_record++;
    CmdListRecord* r = &g->records[index];
    game_function<D1_GAME_ABI void(CmdListRecord*)>(0x0006ac60)(r);
    // ready = 0, as an atomic compare-and-exchange loop (the original's lock cmpxchg)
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

D1_FAITHFUL(007dcce0, cmdlist_begin);

D1_GAME_ABI void cmdlist_end(GfxDevice* device, uint64_t, int32_t kind) {
    const uint32_t need = kind == 1 ? 0x118 : 0x18;  // room for the end label (and the flip's)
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
    int32_t seen = __atomic_load_n(&device->record->ready, __ATOMIC_RELAXED);
    while (!__atomic_compare_exchange_n(&device->record->ready, &seen, 1, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
    }
    CmdListRecord* r = device->record;
    if (r->dcb_range_count != 0 || r->ccb_range_count != 0) {
        GfxGlobals* g = device->globals;
        ++g->ring_count;
        const uint32_t head = g->ring_head;
        g->ring[head & 0x3F] = r;
        ++g->queued;
        r->count_930 = head & 0x3F;
        ++g->ring_head;
        g->context_index ^= 1;
    }
    device->record = nullptr;
    device->context = nullptr;
}

D1_FAITHFUL(007dcec0, cmdlist_end);

namespace {
// SceVideoOutFlipStatus, the fields this reads.
struct FlipStatus {
    uint64_t count, process_time, tsc;
    int64_t arg;
    uint64_t submit_tsc, reserved;
    int32_t gc_queue, flip_pending;
    int32_t current_buffer, reserved2;
};
static_assert(sizeof(FlipStatus) == 0x40);
int sample_index(int64_t n) { return int(int32_t(n)) % 8; }  // (C remainder of the low 32 bits, as the original)
}  // namespace

D1_GAME_ABI bool device_submit_queued(GfxDevice* device) {
    GfxGlobals* g = device->globals;
    if (g->threaded) {
        game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2c60)(g->lock, 0);
        g = device->globals;
    }
    FlipStatus fs;
    game_function<D1_GAME_ABI int(int32_t, FlipStatus*)>(0x012aba50)(g->video_out, &fs);  // sceVideoOutGetFlipStatus
    g = device->globals;
    if (fs.arg >= 0) {  // when the flip with this argument happened (the first time it is seen)
        const int start = sample_index(g->sample_count);
        bool found = false;
        int i = start;
        do {
            FlipSample& sm = g->samples[i];
            if (fs.arg == sm.arg && (found = true, sm.flip_tsc == 0)) {
                sm.flip_tsc = fs.tsc;
                sm.gc_queue = fs.gc_queue;
                sm.flip_pending = fs.flip_pending;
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
        // the GPU must have reached the list before the last flip's (no more than two frames queued)
        while (g = device->globals, int32_t(*image_global<uint32_t*>(0x026e4860) - g->prev_label) < 0)
            if (!game_function<D1_GAME_ABI bool()>(0x000fb860)()) game_function<D1_GAME_ABI int(uint32_t)>(0x012ab3b0)(300);
        int result;
        if (!r->final_close) {
            result = game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*)>(0x00f84740)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count);
        } else {
            const uint64_t now = game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
            const int64_t n = __atomic_fetch_add(&g->sample_count, 1, __ATOMIC_SEQ_CST);
            const int64_t arg = __atomic_fetch_add(&g->flip_count, 1, __ATOMIC_SEQ_CST);
            FlipSample& sm = g->samples[sample_index(n)];
            sm = FlipSample{};
            sm.arg = arg + 1;
            sm.submit_tsc = now;
            g = device->globals;
            // the flip rate: every other vertical blank while frames take longer than 57 ms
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
            game_function<D1_GAME_ABI int(int32_t, int32_t)>(0x012aba60)(device->globals->video_out, g->flip_rate);  // sceVideoOutSetFlipRate
            result = game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*, int32_t, int32_t, int32_t, int64_t)>(0x00f84750)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count,
                device->globals->video_out, device->globals->display_buffer, 1, arg + 1);
        }
        if (result != 0 && r->final_close) {
            // the flip was refused: submit the flip again on its own, from a fresh list on the record's context
            device->record = r;
            GfxContext* c = &device->contexts[r->context_index];
            device->context = c;
            r->submit_count = 0;
            const uint32_t size = game_function<D1_GAME_ABI uint32_t(void*)>(0x007efc00)(&image_global<uint8_t>(kOrdering));
            uint64_t dcb;
            std::memcpy(&dcb, r->dcb_ranges, 8);
            game_function<D1_GAME_ABI void(GfxContext*, uint64_t, uint32_t, int, int)>(0x00f7d2f0)(c, dcb, size, 0, 0);
            uint8_t* cb = reinterpret_cast<uint8_t*>(device->context);
            std::memcpy(cb + 0xC88, cb, 8);
            const uint64_t dcb_end = dcb + (size & ~3u);
            std::memcpy(cb + 0xCA0, &dcb_end, 8);
            uint64_t ccb;
            std::memcpy(&ccb, r->dcb_ranges + 0x200, 8);
            const uint32_t csize = game_function<D1_GAME_ABI uint32_t(void*)>(0x007efc00)(&image_global<uint8_t>(kOrdering));
            game_function<D1_GAME_ABI void(void*, uint64_t, uint32_t, int, int)>(0x00f7d2f0)(cb + 0x80, ccb, csize, 0, 0);
            cb = reinterpret_cast<uint8_t*>(device->context);
            std::memcpy(cb + 0xC98, cb + 0x80, 8);
            const uint64_t ccb_end = (size & ~3u) + ccb;
            std::memcpy(cb + 0xCB0, &ccb_end, 8);
            game_function<D1_GAME_ABI void(GfxContext*)>(0x00f8ede0)(device->context);
            uint8_t* ctx = reinterpret_cast<uint8_t*>(device->context);
            uint64_t cue;
            std::memcpy(&cue, ctx + 0x40, 8);
            if (cue) game_function<D1_GAME_ABI void(void*)>(0x00f84db0)(ctx + 0x40);
            game_function<D1_GAME_ABI void(void*)>(0x00f7e5e0)(ctx);
            const uint16_t z16 = 0;
            const uint32_t z32 = 0;
            std::memcpy(ctx + 0xC84, &z16, 2), std::memcpy(ctx + 0xC80, &z32, 4);
            const uint8_t* labels = image_global<uint8_t*>(kOrdering);
            uint32_t label;
            std::memcpy(&label, labels + uint64_t(uint32_t(r->order_slot)) * 8, 4);
            game_function<D1_GAME_ABI void(GfxContext*, uint32_t, uint32_t, uint32_t*, uint32_t, uint32_t, uint32_t, uint32_t)>(0x00f80c90)(
                device->context, 4, 0, image_global<uint32_t*>(0x026e4860), 1, label, 0, 0);
            game_function<D1_GAME_ABI void(GfxContext*)>(0x00f81220)(device->context);
            game_function<D1_GAME_ABI void(CmdListRecord*, GfxContext*, int32_t, uint32_t, int32_t)>(0x007db810)(
                device->record, device->context, 4, 0xFFFFFFFF, 1);
            device->context->dcb_begin = device->context->dcb_cursor;
            device->context->ccb_begin = device->context->ccb_cursor;
            game_function<D1_GAME_ABI int(int32_t, void*, void*, void*, void*, int32_t, int32_t, int32_t, int64_t)>(0x00f84750)(
                r->submit_count, r->dcb_ranges, &r->dcb_range_count, r->dcb_ranges + 0x200, &r->ccb_range_count,
                device->globals->video_out, device->globals->display_buffer, 1, 0);
            device->record = nullptr;
            device->context = nullptr;
        }
        g = device->globals;
        tail = g->ring_tail;
    }
    if (g->threaded) game_function<D1_GAME_ABI void(uint32_t, uint32_t)>(0x000f2dc0)(g->lock, 0);
    return true;
}

D1_FAITHFUL(007dd060, device_submit_queued);

}  // namespace d1::engine::gfx
