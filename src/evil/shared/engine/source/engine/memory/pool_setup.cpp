// Creation and use of the memory pools at startup. Proposed path and names.
// See tests/replay/verify_pool_setup.py.
#include <cstring>

#include "index_heap.h"
#include "memory_pool.h"
#include "slot_array.h"

namespace d1::engine::cortex {
namespace {
template<class... Args>
void out_of_memory(uint64_t text, Args... args) {
    game_function<D1_GAME_ABI void(uint32_t)>(0x000c22b0)(1);
    const auto* message = &image_global<char>(text);
    using Handler = D1_GAME_ABI void(int, const char*, ...);
    if (auto* handler = image_global<Handler*>(0x01a231f0)) {
        handler(0, message, args...);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(message, args...);
        __builtin_trap();  // The original deliberately faults on a write to address 1.
    }
}

uint64_t reserve(VirtualRegion& r, uint32_t type, uint64_t initial, uint64_t size, const char* name) {
    if (signed_value(size) < signed_value(initial)) size = initial;
    return game_function<decltype(region_reserve)>(0x000b4780)(type, size, name, &r);
}
uint64_t commit(VirtualRegion& r, uint64_t n, bool top) {
    return game_function<decltype(region_commit)>(0x000b4630)(&r, n, top);
}

void* allocate(uint64_t bytes, uint32_t id, bool top, uint64_t select, uint64_t alignment, uint64_t totals) {
    const auto pool = game_function<D1_GAME_ABI int32_t()>(select)();
    const auto n = (bytes + alignment - 1) & -alignment;
    const auto p = game_function<D1_GAME_ABI uint64_t(uint64_t, uint32_t, uint8_t, int32_t)>(0x000b2bd0)(
        n, id, top, pool);
    if (p) {
        image_global<uint64_t>(totals) += n;
        image_global<uint64_t>(totals + 8 + uint64_t(id) * 8) += n;
    } else {
        out_of_memory(0x016139dc, n, id);
    }
    return reinterpret_cast<void*>(p);
}
}  // namespace

D1_GAME_ABI uint16_t pool_make_region_heap(uint32_t access, uint64_t initial, uint64_t size,
                                          uint32_t id, const char* name) {
    game_function<D1_GAME_ABI void()>(0x000b2a50)();
    int32_t pool;
    uint8_t top;
    game_function<D1_GAME_ABI void(uint32_t, int32_t*, uint8_t*)>(0x000b2a70)(access, &pool, &top);
    const auto index = game_function<D1_GAME_ABI uint16_t(uint32_t, IndexChain*, const char*)>(0x000b3430)(
        access, nullptr, name);
    if (index != kNoNode) {
        const auto type = game_function<D1_GAME_ABI uint32_t(int32_t)>(0x000b3080)(pool);
        VirtualRegion region;
        reserve(region, type, initial, size, name);
        const auto address = commit(region, initial, false);
        if (auto* h = block_table().item<IndexHeap>(index)) {
            game_function<D1_GAME_ABI void(Block*, uint32_t, uint32_t, uint64_t, uint64_t,
                                           uint32_t, uint16_t, const char*)>(0x000af390)(
                &h->block, 3, access, region.base, region.low_committed, id, kNoNode, name);
            h->wide_header = 0;
            h->block.ready = 1;  // B0332: this is before the initial commit result is checked.
            h->immediate_free = 1;
            h->grow = 1;
            // The three trailing bytes of the region are untouched.
            std::memcpy(&h->region, &region, offsetof(VirtualRegion, unknown_2d));
            game_function<D1_GAME_ABI void(IndexHeap*)>(0x000affc0)(h);
        }
        if (!address && signed_value(initial) > 0) out_of_memory(0x01613893, name, initial);
    }
    game_function<D1_GAME_ABI void()>(0x000b2a60)();
    return index;
}
D1_FAITHFUL(000b21c0, pool_make_region_heap);

D1_GAME_ABI uint8_t* fixed_pool_attach(SlotBlock* b, uint8_t* const* source) {
    game_function<D1_GAME_ABI void(Block*, uint8_t* const*)>(0x000af560)(&b->block, source);
    return b->slots.data = *source;
}
D1_FAITHFUL(000b26b0, fixed_pool_attach);

D1_GAME_ABI void fixed_pool_detach(SlotBlock* b) {
    game_function<D1_GAME_ABI void(Block*)>(0x000af580)(&b->block);
    b->slots.data = nullptr;
}
D1_FAITHFUL(000b26e0, fixed_pool_detach);

D1_GAME_ABI void pool_setup(int32_t index, uint32_t type, uint64_t initial, uint64_t size, bool top) {
    auto& p = memory_pool(index);
    p.high_linear = p.needs_tidy = 0;
    p.base = p.high_used = p.low_used = p.committed = 0;
    p.type = type;
    const char* name = &image_global<char>(0x012ad038);
    const bool allocate_region = initial || (size && fixed_sizes());
    if (allocate_region) {
        const auto base = reserve(p.region, type, initial, size, name);
        if (!initial) p.base = base;
        else {
            const auto address = commit(p.region, initial, top);
            if (!top) p.base = address;
            else if (address) p.base = p.region.base;
        }
    }
    p.high = p.low = {kNoNode, kNoNode, 0};
    if (allocate_region && !p.base) out_of_memory(0x01613964, name, name, initial);
    else p.committed = initial;
}
D1_FAITHFUL(000b3c30, pool_setup);

D1_GAME_ABI int64_t memory_add_tidy_listener(TidyListeners::Listener listener) {
    auto& listeners = image_global<TidyListeners>(kTidyListeners);
    const int64_t index = listeners.count;
    listeners.count = int32_t(uint32_t(index) + 1);
    // B0333: no capacity check before writing the next slot.
    image_global<TidyListeners::Listener>(kTidyListeners + 8 + index * 8) = listener;
    return index;
}
D1_FAITHFUL(000b4250, memory_add_tidy_listener);

D1_GAME_ABI void* pool_alloc_128(uint64_t bytes, uint32_t id) {
    return allocate(bytes, id, false, 0x00001df0, 128, 0x01afa520);
}
D1_FAITHFUL(000b48f0, pool_alloc_128);

D1_GAME_ABI void* pool_alloc_128_by_id(uint64_t bytes, uint32_t id) {
    return allocate(bytes, id, id != 7, 0x000691b0, 128, 0x01afa520);
}
D1_FAITHFUL(000b49b0, pool_alloc_128_by_id);

D1_GAME_ABI void* pool_alloc_256_by_id(uint64_t bytes, uint32_t id) {
    return allocate(bytes, id, id != 7, 0x00059710, 256, 0x01afa6d8);
}
D1_FAITHFUL(000b4a60, pool_alloc_256_by_id);

}  // namespace d1::engine::cortex
