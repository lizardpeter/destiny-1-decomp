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
    r->unknown_024 = 0;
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

}  // namespace d1::engine::gfx
