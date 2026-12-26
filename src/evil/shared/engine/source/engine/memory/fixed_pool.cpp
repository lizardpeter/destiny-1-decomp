// Fixed-size slots, reached by address or by 16-bit index. Proposed names and path.
// See tests/replay/verify_memory_blocks.py and the two pairs in disasm/000b0000.asm.
#include <bit>
#include <cstddef>
#include <cstring>

#include "slot_array.h"

namespace d1::engine::cortex {
namespace {
void charge(SlotBlock* pool) {
    pool->block.used += pool->slots.stride;
    if (std::bit_cast<int64_t>(pool->block.used) > std::bit_cast<int64_t>(pool->block.peak))
        pool->block.peak = pool->block.used;
}

uint16_t pop(SlotArray& slots) {
    const uint16_t index = slots.head;
    auto* link = slots.slot(index) + slots.link_offset;
    std::memcpy(&slots.head, link, sizeof(slots.head));
    std::memset(link, 0, 4);
    if (slots.occupied) slots.occupied->words[index >> 5] |= 1u << (index & 31);
    --slots.available;
    return index;
}

void push(SlotArray& slots, uint16_t index, bool indexed) {
    const uint16_t marker = 0xfefe;
    std::memcpy(slots.slot(index) + slots.link_offset + 2, &marker, sizeof(marker));
    if (slots.occupied) slots.occupied->words[index >> 5] &= ~(1u << (index & 31));
    if (!indexed || slots.head != 0xfffe) {
        std::memcpy(slots.slot(index) + slots.link_offset, &slots.head, sizeof(slots.head));
        slots.head = index;
    }
    ++slots.available;
}
}  // namespace

D1_GAME_ABI void* fixed_pool_alloc(SlotBlock* pool) {
    void* result = nullptr;
    if (pool->slots.available) result = pool->slots.slot(pop(pool->slots));
    charge(pool);  // B0288: even an empty pool charges one stride.
    return result;
}
D1_FAITHFUL(000b0550, fixed_pool_alloc);

D1_GAME_ABI void fixed_pool_free(SlotBlock* pool, void* address) {
    pool->block.used -= pool->slots.stride;
    const auto delta = std::bit_cast<int64_t>(uintptr_t(address) - uintptr_t(pool->slots.data));
    push(pool->slots, uint16_t(delta / pool->slots.stride), false);
}
D1_FAITHFUL(000b0620, fixed_pool_free);

D1_GAME_ABI uint16_t fixed_pool_alloc_index(SlotBlock* pool) {
    if (!pool->slots.available) return 0xffff;
    const uint16_t index = pop(pool->slots);
    if (index != 0xffff) charge(pool);
    return index;
}
D1_FAITHFUL(000b25e0, fixed_pool_alloc_index);

D1_GAME_ABI void fixed_pool_free_index(SlotBlock* pool, uint16_t index) {
    if (index != 0xffff) pool->block.used -= pool->slots.stride;
    push(pool->slots, index, true);  // B0289: the sentinel skips the charge adjustment only.
}
D1_FAITHFUL(000b2700, fixed_pool_free_index);

D1_GAME_ABI void* fixed_pool_address(const SlotBlock* pool, uint32_t index) {
    return pool->slots.slot(index);
}
D1_FAITHFUL(000b27a0, fixed_pool_address);

}  // namespace d1::engine::cortex
