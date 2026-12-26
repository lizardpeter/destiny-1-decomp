// Build the slots and their optional occupancy bitmap and materialise linked indices.
// Proposed names and path; tests/replay/verify_slot_array.py.
#include <bit>
#include <cstring>

#include "engine/containers/index_list.h"
#include "slot_array.h"

namespace d1::engine::cortex {
namespace {
void clear(void* dst, uint64_t size) {
    game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(dst, 0, size);
}

struct IndexSnapshot {
    uint32_t count;
    uint8_t pad[4];
    uint64_t addresses[1024];
};
static_assert(offsetof(IndexSnapshot, addresses) == 8 && sizeof(IndexSnapshot) == 0x2008);
}  // namespace

D1_GAME_ABI void slot_array_reset(SlotArray* slots) {
    if (slots->head != 0xfffe) slots->head = 0;
    slots->available = slots->capacity;
    for (uint32_t i = 0; i < slots->capacity; ++i) {
        auto* link = slots->slot(i) + slots->link_offset;
        const uint16_t marker = 0xfefe;
        std::memcpy(link + 2, &marker, 2);
        if (slots->occupied) slots->occupied->words[i >> 5] &= ~(1u << (i & 31));
        const uint16_t next = i + 1 == slots->capacity ? kNoNode : uint16_t(i + 1);
        std::memcpy(link, &next, 2);
    }
    if (auto* bitmap = slots->occupied) clear(bitmap->words, bitmap->bytes);
}
D1_FAITHFUL(00076a10, slot_array_reset);

D1_GAME_ABI void slot_array_init(SlotArray* slots, uint32_t stride, uint32_t offset, uint16_t count,
                                 uint8_t* data, SlotBitmap* bitmap, uint64_t bitmap_bytes, uint8_t linked) {
    slots->capacity = slots->initial_count = count;
    slots->stride = stride;
    slots->link_offset = offset;
    slots->head = linked ? 0 : 0xfffe;
    slots->data = data;
    if (bitmap) {
        bitmap->words = reinterpret_cast<uint32_t*>(bitmap + 1);
        bitmap->bits = uint32_t((bitmap_bytes - sizeof(SlotBitmap)) * 8);
        const int64_t bits = std::bit_cast<int32_t>(bitmap->bits);
        // B0313: the final partial word is counted as a whole word.
        bitmap->bytes = (uint64_t(bits + 31) >> 3) & ~uint64_t(3);
        clear(bitmap->words, bitmap->bytes);
    }
    slots->occupied = bitmap;
    game_function<decltype(slot_array_reset)>(0x00076a10)(slots);
}
D1_FAITHFUL(00076970, slot_array_init);

D1_GAME_ABI void fixed_pool_reset(SlotBlock* pool) {
    game_function<decltype(slot_array_reset)>(0x00076a10)(&pool->slots);
}
D1_FAITHFUL(000b06b0, fixed_pool_reset);

D1_GAME_ABI IndexSnapshot* index_chain_snapshot(uint64_t base, uint32_t stride, const IndexLink* links, uint16_t first) {
    auto* out = game_function<D1_GAME_ABI IndexSnapshot*(uint64_t)>(0x012aacb0)(sizeof(IndexSnapshot));
    clear(out, sizeof(IndexSnapshot));
    uint32_t count = 0;
    // B0312: stop after 1024 links, even if the chain continues.
    while (first != kNoNode && count < 1024) {
        const auto offset = std::bit_cast<int32_t>(first * stride);
        out->addresses[count++] = base + int64_t(offset);
        first = links[first].next;
    }
    out->count = count;
    return out;
}
D1_FAITHFUL(00076b40, index_chain_snapshot);

}  // namespace d1::engine::cortex
