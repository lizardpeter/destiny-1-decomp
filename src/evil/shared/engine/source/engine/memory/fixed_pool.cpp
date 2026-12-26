// Fixed-size slots, reached by address or by 16-bit index. Proposed names and path.
// See tests/replay/verify_memory_blocks.py and the two pairs in disasm/000b0000.asm.
#include <bit>
#include <cstddef>
#include <cstring>

#include "d1/image.h"

namespace d1::engine {
namespace {
struct Occupancy {
    uint8_t unknown[0x10];
    uint32_t* words;
};
struct FixedPool {
    uint8_t unknown[0x58];
    uint64_t used, peak;
    uint8_t unknown_68[0x18];
    uint8_t* slots;
    Occupancy* occupied;
    uint32_t stride, link_offset;
    uint16_t available;
    uint8_t unknown_9a[4];
    uint16_t head;
};
static_assert(offsetof(Occupancy, words) == 0x10);
static_assert(offsetof(FixedPool, used) == 0x58 && offsetof(FixedPool, peak) == 0x60);
static_assert(offsetof(FixedPool, slots) == 0x80 && offsetof(FixedPool, occupied) == 0x88);
static_assert(offsetof(FixedPool, stride) == 0x90 && offsetof(FixedPool, link_offset) == 0x94);
static_assert(offsetof(FixedPool, available) == 0x98 && offsetof(FixedPool, head) == 0x9e);

uint8_t* slot(const FixedPool* pool, uint32_t index) {
    // IMUL uses the low 32 bits; the address addition is 64-bit.
    return reinterpret_cast<uint8_t*>(uintptr_t(pool->slots) + index * pool->stride);
}

void charge(FixedPool* pool) {
    pool->used += pool->stride;
    if (std::bit_cast<int64_t>(pool->used) > std::bit_cast<int64_t>(pool->peak))
        pool->peak = pool->used;
}

uint16_t pop(FixedPool* pool) {
    const uint16_t index = pool->head;
    auto* link = slot(pool, index) + pool->link_offset;
    std::memcpy(&pool->head, link, sizeof(pool->head));
    std::memset(link, 0, 4);
    if (pool->occupied) pool->occupied->words[index >> 5] |= 1u << (index & 31);
    --pool->available;
    return index;
}

void push(FixedPool* pool, uint16_t index, bool indexed) {
    const uint16_t marker = 0xfefe;
    std::memcpy(slot(pool, index) + pool->link_offset + 2, &marker, sizeof(marker));
    if (pool->occupied) pool->occupied->words[index >> 5] &= ~(1u << (index & 31));
    if (!indexed || pool->head != 0xfffe) {
        std::memcpy(slot(pool, index) + pool->link_offset, &pool->head, sizeof(pool->head));
        pool->head = index;
    }
    ++pool->available;
}
}  // namespace

D1_GAME_ABI void* fixed_pool_alloc(FixedPool* pool) {
    void* result = nullptr;
    if (pool->available) result = slot(pool, pop(pool));
    charge(pool);  // B0288: even an empty pool charges one stride.
    return result;
}
D1_FAITHFUL(000b0550, fixed_pool_alloc);

D1_GAME_ABI void fixed_pool_free(FixedPool* pool, void* address) {
    pool->used -= pool->stride;
    const auto delta = std::bit_cast<int64_t>(uintptr_t(address) - uintptr_t(pool->slots));
    push(pool, uint16_t(delta / pool->stride), false);
}
D1_FAITHFUL(000b0620, fixed_pool_free);

D1_GAME_ABI uint16_t fixed_pool_alloc_index(FixedPool* pool) {
    if (!pool->available) return 0xffff;
    const uint16_t index = pop(pool);
    if (index != 0xffff) charge(pool);
    return index;
}
D1_FAITHFUL(000b25e0, fixed_pool_alloc_index);

D1_GAME_ABI void fixed_pool_free_index(FixedPool* pool, uint16_t index) {
    if (index != 0xffff) pool->used -= pool->stride;
    push(pool, index, true);  // B0289: the sentinel skips the charge adjustment only.
}
D1_FAITHFUL(000b2700, fixed_pool_free_index);

D1_GAME_ABI void* fixed_pool_address(const FixedPool* pool, uint32_t index) {
    return slot(pool, index);
}
D1_FAITHFUL(000b27a0, fixed_pool_address);

}  // namespace d1::engine
