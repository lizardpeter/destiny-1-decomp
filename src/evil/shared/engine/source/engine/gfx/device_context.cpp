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
    r->unknown_028 = 0;
    r->count_730 = 0;
    r->count_830 = 0;
    r->count_930 = 0;
    std::memset(r->ranges, 0, sizeof r->ranges);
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

}  // namespace d1::engine::gfx
