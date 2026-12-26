// Container lifetimes and access-dependent placement in the manager's index chains.
// Proposed path and names; tests/replay/verify_pool_containers.py.
#include <cstring>

#include "memory_pool.h"

namespace d1::engine::cortex {
namespace {
struct SlotBlock {
    Block block;
    uint8_t slots[0x20];  // constructed by 00076970
};
struct IndexSetup {
    Block block;
    uint8_t unknown_80[0x44];
    uint8_t wide_header, unknown_c5, flag_c6, flag_c7;
    uint8_t unknown_c8[0x20];
    VirtualRegion region;
};
static_assert(offsetof(SlotBlock, slots) == 0x80);
static_assert(offsetof(IndexSetup, wide_header) == 0xc4 && offsetof(IndexSetup, flag_c6) == 0xc6);
static_assert(offsetof(IndexSetup, flag_c7) == 0xc7 && offsetof(IndexSetup, region) == 0xe8);

void lock() { game_function<D1_GAME_ABI void()>(0x000b2a50)(); }
void unlock() { game_function<D1_GAME_ABI void()>(0x000b2a60)(); }
uint64_t rounded(uint64_t bytes) { return (bytes + 127) & ~uint64_t(127); }

struct Reservation {
    uint16_t index = kNoNode;
    Block* block = nullptr;
    uint8_t* base;

    Reservation(uint32_t access, uint64_t bytes, uint32_t id, const char* name) {
        base = game_function<D1_GAME_ABI uint8_t*(uint32_t, uint64_t, uint32_t, uint16_t*, Block**, const char*)>(
            0x000b30d0)(access, bytes, id, &index, &block, name);
    }

    void init(uint32_t kind, uint32_t access, uint64_t bytes, uint32_t id, const char* name) {
        game_function<D1_GAME_ABI void(Block*, uint32_t, uint32_t, uint8_t*, uint64_t, uint32_t, uint16_t, const char*)>(
            0x000af390)(block, kind, access, base, bytes, id, kNoNode, name);
    }
};

uint16_t make_slots(uint32_t kind, uint32_t access, uint64_t stride, uint32_t count, uint32_t id, const char* name) {
    lock();
    const auto bytes = rounded(stride * count);
    Reservation r(access, bytes, id, name);
    if (r.base && r.block) {
        r.init(kind, access, bytes, id, name);
        auto& slots = reinterpret_cast<SlotBlock*>(r.block)->slots;
        std::memset(slots, 0, sizeof(slots));
        // B0309: the backing uses the entire count but 00076970 stores only its low word.
        game_function<D1_GAME_ABI void(void*, uint32_t, uint32_t, uint16_t, void*, void*, uint64_t, uint8_t)>(
            0x00076970)(slots, uint32_t(stride), 0, uint16_t(count), r.base, nullptr, 0, 1);
        r.block->ready = 1;
    }
    unlock();
    return r.index;
}

uint8_t finish(Block* b, uint16_t index) {
    game_function<D1_GAME_ABI void(Block*)>(0x000af380)(b);
    const auto ok = game_function<D1_GAME_ABI uint8_t(uint32_t)>(0x000b34f0)(index);
    unlock();
    return ok;
}

int32_t pool_for(uint32_t access) {
    return access - 1 < 10 ? image_global<int32_t>(0x015b5b60 + 4 * (access - 1)) : 0;
}
IndexChain* chain_for(uint32_t access) {
    auto& p = memory_pool(pool_for(access));
    const bool high = access - 1 >= 10 || image_global<uint8_t>(0x015b5b4d + access - 1);
    return high ? &p.high : &p.low;
}
uint16_t take_reserved(bool upper, IndexChain* chain) {
    return game_function<D1_GAME_ABI uint16_t(IndexListPool*, bool, IndexChain*)>(0x00076fa0)(
        &block_table(), upper, chain);
}
}  // namespace

D1_GAME_ABI uint16_t pool_make_slots(uint32_t access, uint64_t stride, uint32_t count, uint32_t id, const char* name) {
    return make_slots(1, access, stride, count, id, name);
}
D1_FAITHFUL(000b0730, pool_make_slots);

D1_GAME_ABI uint8_t pool_destroy_slots(uint16_t index) {
    lock();
    auto* b = block_table().item<SlotBlock>(index);
    game_function<D1_GAME_ABI void(void*)>(0x00075860)(b->slots);
    return finish(&b->block, index);
}
D1_FAITHFUL(000b0850, pool_destroy_slots);

D1_GAME_ABI uint16_t pool_make_heap(uint32_t access, uint64_t size, uint32_t id, const char* name) {
    lock();
    const auto bytes = rounded(size);
    Reservation r(access, bytes, id, name);
    if (r.base) {
        game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(r.base, 0, bytes);
        if (r.block) {
            r.init(2, access, bytes, id, name);
            auto* b = reinterpret_cast<HeapBlock*>(r.block);
            auto* heap = game_function<D1_GAME_ABI small_heap::Heap*(void*, uint64_t, uint32_t)>(
                0x000b5940)(r.base, bytes, 0);
            b->heap = heap;
            b->block.ready = 1;
            // B0310: the original measures the heap even if creation returned null.
            const auto used = game_function<D1_GAME_ABI uint64_t(small_heap::Heap*)>(0x000b6fa0)(heap);
            game_function<D1_GAME_ABI void(Block*, uint64_t)>(0x000af4b0)(r.block, used);
        }
    }
    unlock();
    return r.index;
}
D1_FAITHFUL(000b0c70, pool_make_heap);

D1_GAME_ABI uint8_t pool_destroy_heap(uint16_t index) {
    lock();
    auto* b = block_table().item<HeapBlock>(index);
    game_function<D1_GAME_ABI uint64_t(small_heap::Heap*)>(0x000b5b40)(b->heap);
    return finish(&b->block, index);
}
D1_FAITHFUL(000b0d70, pool_destroy_heap);

D1_GAME_ABI uint16_t pool_make_index_heap(uint32_t access, uint64_t size, uint32_t id, const char* name) {
    lock();
    const auto bytes = rounded(size);
    Reservation r(access, bytes, id, name);
    if (r.block && r.base) {
        r.init(3, access, bytes, id, name);
        auto* b = reinterpret_cast<IndexSetup*>(r.block);
        b->wide_header = 0;
        b->block.ready = 1;
        b->flag_c6 = 1;
        b->flag_c7 = 0;
        game_function<D1_GAME_ABI void(IndexSetup*)>(0x000affc0)(b);
    }
    unlock();
    return r.index;
}
D1_FAITHFUL(000b20e0, pool_make_index_heap);

D1_GAME_ABI uint8_t pool_destroy_index_heap(uint16_t index) {
    lock();
    return finish(block_table().item<Block>(index), index);
}
D1_FAITHFUL(000b23c0, pool_destroy_index_heap);

D1_GAME_ABI uint8_t pool_destroy_region_heap(uint16_t index) {
    lock();
    game_function<decltype(region_clear)>(0x000b4750)(&block_table().item<IndexSetup>(index)->region);
    game_function<D1_GAME_ABI void(Block*)>(0x000af380)(block_table().item<Block>(index));
    const auto ok = game_function<D1_GAME_ABI uint8_t(uint64_t, IndexChain*)>(0x000b35b0)(index, nullptr);
    unlock();
    return ok;
}
D1_FAITHFUL(000b2400, pool_destroy_region_heap);

D1_GAME_ABI uint16_t pool_make_indexed_slots(uint32_t access, uint64_t stride, uint32_t count, uint32_t id, const char* name) {
    return make_slots(4, access, stride, count, id, name);
}
D1_FAITHFUL(000b27c0, pool_make_indexed_slots);

D1_GAME_ABI uint16_t pool_take_reserved(uint32_t access) {
    auto& p = memory_pool(3);
    return take_reserved(false, access == 5 ? &p.high : &p.low);
}
D1_FAITHFUL(000b30a0, pool_take_reserved);

D1_GAME_ABI uint16_t pool_take_record(uint32_t access, IndexChain* chain) {
    if (!chain) chain = chain_for(access);
    if (access == 3 || access == 4 || access == 5) return take_reserved(access == 3, chain);
    return uint16_t(game_function<D1_GAME_ABI uint32_t(IndexListPool*, bool, IndexChain*)>(0x00077010)(
        &block_table(), access != 10, chain));
}
D1_FAITHFUL(000b3430, pool_take_record);

D1_GAME_ABI uint8_t pool_release_block(uint32_t index) {
    auto* b = block_table().item<Block>(index);
    const auto access = b->access;
    const auto pool = pool_for(access);
    // This caller encodes the high-end choices in the instruction stream (000b3530).
    const bool high = access - 1 >= 10 || ((0x270u >> (access - 1)) & 1u);
    auto* base = b->base;
    const auto bytes = b->bytes;
    const auto id = game_function<D1_GAME_ABI uint32_t(Block*)>(0x000af410)(b);
    if (!game_function<D1_GAME_ABI uint8_t(void*, uint64_t, uint32_t, uint8_t, int32_t)>(
            0x000b2f40)(base, bytes, id, high, pool)) return 0;
    auto& p = memory_pool(pool);
    game_function<D1_GAME_ABI uint8_t(uint64_t, IndexChain*)>(0x000b35b0)(uint16_t(index), high ? &p.high : &p.low);
    return 1;
}
D1_FAITHFUL(000b34f0, pool_release_block);

D1_GAME_ABI uint8_t pool_release_record(uint64_t index, IndexChain* chain) {
    const auto access = block_table().item<Block>(index)->access;
    if (!chain) chain = chain_for(access);
    if (access == 3 || access == 4 || access == 5) {
        game_function<D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t)>(0x00077390)(
            &block_table(), chain, &image_global<IndexChain>(kLastBlocks), uint16_t(index));
    } else {
        game_function<D1_GAME_ABI uint32_t(IndexListPool*, IndexChain*, uint64_t)>(
            access == 10 ? 0x00077310 : 0x00077290)(&block_table(), chain, uint16_t(index));
    }
    return 1;
}
D1_FAITHFUL(000b35b0, pool_release_record);

}  // namespace d1::engine::cortex
