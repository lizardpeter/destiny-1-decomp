// The command lists' memory and labels, enhanced (P0091): a list is a native command buffer, so there is no console
// command memory: no pool (the engine asks for 99 MB), no blocks for a list, no console contexts to write into. What
// stays is the ordering: each list's label, which the native submission reaches when the GPU has finished the list.
#include "engine/gfx/command_memory.h"

#include <cstring>

#include "os.h"

namespace d1::engine::gfx {

// The pool is made empty, so what reads it (the frame's block count, the labels' release) finds none.
D1_GAME_ABI void ordering_init_enhanced(OrderingSystem* o, uint32_t bytes) {
    void* pool = game_function<D1_GAME_ABI void*(uint64_t)>(0x012aacb0)(0x50);  // (operator new)
    game_function<D1_GAME_ABI void(void*)>(0x0006b100)(pool);
    o->pool = pool;
    game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t)>(0x0006b150)(pool, kCommandBlockBytes, bytes);
    game_function<D1_GAME_ABI void(OrderingSystem*, void*, uint32_t)>(0x007ef560)(o, pool, 0);
}
D1_ENHANCED(007ef7d0, ordering_init_enhanced);

D1_GAME_ABI void ordering_list_memory_enhanced(OrderingSystem*, GfxContext**) {}
D1_ENHANCED(007ef9c0, ordering_list_memory_enhanced);

D1_GAME_ABI void ordering_end_label_enhanced(OrderingSystem* o, uint32_t, uint32_t slot, CmdListRecord*, GfxContext*) {
    ListLabel* label = &o->labels[slot];
    label->block = -1;  // (no blocks to take back)
    __atomic_store_n(&label->value, label->value - 0x80000, __ATOMIC_SEQ_CST);
}
D1_ENHANCED(007ef3a0, ordering_end_label_enhanced);

// P0119: the PC's sleep. A list has no blocks to give back.
D1_GAME_ABI void ordering_retire_oldest_enhanced(OrderingSystem* o) {
    auto* const place = reinterpret_cast<uint32_t*>(o->shared + 8);
    uint32_t oldest = __atomic_load_n(place, __ATOMIC_SEQ_CST);
    ListLabel* const label = &o->labels[oldest];
    const int32_t value = label->value;
    while (int32_t(uint32_t(*o->reached) - uint32_t(value)) < 0) {
        os::sleep_us(30);
        if (o->waits_to_report != 0) --o->waits_to_report;
    }
    if (!__atomic_compare_exchange_n(place, &oldest, (oldest + 1) % kOrderingLabels, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) return;
    label->value = 0, label->block = kLabelFreed;
}
D1_ENHANCED(007ef180, ordering_retire_oldest_enhanced);

D1_GAME_ABI bool worker_device_init_enhanced(GfxDevice* device, GfxGlobals* globals) {
    device->globals = globals;
    const uint32_t one = 1;
    std::memcpy(reinterpret_cast<uint8_t*>(device) + 0x28, &one, 4);
    std::memset(device->contexts, 0, sizeof device->contexts);
    __atomic_exchange_n(reinterpret_cast<int32_t*>(&device->state_10), 1, __ATOMIC_SEQ_CST);
    return true;
}
D1_ENHANCED(007e5d50, worker_device_init_enhanced);

}  // namespace d1::engine::gfx
