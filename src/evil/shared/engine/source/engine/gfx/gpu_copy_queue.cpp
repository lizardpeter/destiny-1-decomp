// The engine's memory copy queue (include/engine/gfx/gpu_copy_queue.h).
#include "engine/gfx/gpu_copy_queue.h"

namespace d1::engine::gfx {

D1_GAME_ABI bool gpu_copy_queue_reserve_entry(uint64_t dst, uint64_t src, uint32_t bytes, CopyDone* done,
                                              const uint64_t* a, const uint64_t* b, uint8_t* record) {
    if (record == nullptr) {
        uint8_t* const ring = image_global<uint8_t*>(0x026df268);
        auto* const cursor = reinterpret_cast<uint64_t*>(ring + 0x28000);
        uint64_t seen = *cursor;
        uint32_t tail;
        for (;;) {
            tail = uint32_t(seen >> 32);
            const uint32_t next = tail == 0x9FF ? 0 : tail + 1;
            if (next == uint32_t(seen)) return false;  // (full)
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
    record[0x3c] = 0;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_exchange_n(reinterpret_cast<uint32_t*>(record), 1u, __ATOMIC_SEQ_CST);
    return true;
}
D1_FAITHFUL(007da960, gpu_copy_queue_reserve_entry);

D1_GAME_ABI void gpu_copy_queue_label_init() {
    auto* const label = game_function<D1_GAME_ABI uint32_t*(uint32_t, uint32_t)>(0x000b49b0)(4, 0xe);
    image_global<uint32_t*>(0x026df288) = label;
    *label = image_global<uint32_t>(0x026df280) - 1;
}
D1_FAITHFUL(007db230, gpu_copy_queue_label_init);

}  // namespace d1::engine::gfx
