#pragma once
#include "engine/gfx/device_context.h"
#include <atomic>
#include <iterator>

namespace d1::engine::gfx {
// The scheduler serializes ring updates. A reserved worker slot may still
// be recording. Acquire its publication before reading the list or flip bit.
inline CmdListRecord* ready_record(GfxGlobals& g, uint32_t tail) {
    if (tail - g.ring_head <= 0x80000000u) return nullptr;
    auto* r = g.ring[tail % std::size(g.ring)];
    return r && std::atomic_ref(r->ready).load(std::memory_order_acquire) ? r : nullptr;
}
inline void consume_record(GfxGlobals& g) {
    g.ring[g.ring_tail % std::size(g.ring)] = nullptr;
    ++g.ring_tail;
}
inline void queue_record(GfxGlobals& g, CmdListRecord& r) {
    ++g.ring_count;
    r.count_930 = g.ring_head % std::size(g.ring);
    g.ring[r.count_930] = &r;
    ++g.queued;
    ++g.ring_head;
}
inline void publish_record(CmdListRecord& r) {
    std::atomic_ref(r.ready).store(1, std::memory_order_seq_cst);
}
}
