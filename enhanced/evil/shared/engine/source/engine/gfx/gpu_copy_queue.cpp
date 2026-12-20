// The engine's memory copy queue on the PC (P0074; faithful: src/.../gfx/gpu_copy_queue.cpp).
//
// The memory the engine moves (tag data during defragmentation) is host memory; the GPU only ever reads its own
// Vulkan copies of it. So a queued copy is a memmove done at the engine's call, and the record is published
// already done (issued, with a sequence the completion label has reached): the engine's consumer (007dacf0)
// has nothing to issue, and its completion pass (007dab10) calls the completion in the queue's own order, as
// before. No command list, DMA packet or GPU label is involved; the label is a host variable.
#include "engine/gfx/gpu_copy_queue.h"

#include <cstring>

namespace d1::engine::gfx {

namespace {
uint32_t g_label;  // the completion label: host memory, as a PC engine keeps a counter
}

D1_GAME_ABI bool gpu_copy_queue_reserve_entry_enhanced(uint64_t dst, uint64_t src, uint32_t bytes, CopyDone* done,
                                                       const uint64_t* a, const uint64_t* b, uint8_t* record) {
    if (record == nullptr) {
        uint8_t* const ring = image_global<uint8_t*>(0x026df268);
        auto* const cursor = reinterpret_cast<uint64_t*>(ring + 0x28000);
        uint64_t seen = *cursor;
        uint32_t tail;
        for (;;) {
            tail = uint32_t(seen >> 32);
            const uint32_t next = tail == 0x9FF ? 0 : tail + 1;
            if (next == uint32_t(seen)) return false;
            if (__atomic_compare_exchange_n(cursor, &seen, uint64_t(next) << 32 | uint32_t(seen), false,
                                            __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
                break;
        }
        record = ring + uint64_t(tail) * 0x40;
        if (record == nullptr) return false;
    }
    const uint64_t va = *a, vb = *b;
    game_function<D1_GAME_ABI void(uint64_t, uint64_t, uint32_t, CopyDone*, const uint64_t*, const uint64_t*, uint8_t*)>(
        0x007db260)(dst, src, bytes, done, &va, &vb, record);
    // P0074: the copy, now (the original's consumer splits an overlapping forward copy into gap-sized pieces;
    // memmove is correct for every overlap). A size of 0 or less copies nothing, as the original's issue loop.
    if (int32_t(bytes) > 0) std::memmove(reinterpret_cast<void*>(dst), reinterpret_cast<const void*>(src), bytes);
    *reinterpret_cast<uint32_t*>(record + 0x38) = __atomic_load_n(image_global<uint32_t*>(0x026df288), __ATOMIC_ACQUIRE);
    record[0x3c] = 1;  // (issued: done, with a sequence the label has reached)
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_exchange_n(reinterpret_cast<uint32_t*>(record), 1u, __ATOMIC_SEQ_CST);
    return true;
}
D1_ENHANCED(007da960, gpu_copy_queue_reserve_entry_enhanced);

D1_GAME_ABI void gpu_copy_queue_label_init_enhanced() {
    image_global<uint32_t*>(0x026df288) = &g_label;  // P0074: host memory, not a GPU allocation
    g_label = image_global<uint32_t>(0x026df280) - 1;
}
D1_ENHANCED(007db230, gpu_copy_queue_label_init_enhanced);

}  // namespace d1::engine::gfx
