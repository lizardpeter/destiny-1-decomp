// Assign backing memory and a record to a container. Proposed names and path.
// The type-zero callers inline the final record setup. See tests/replay/verify_pool_reservation.py.
#include "memory_pool.h"

namespace d1::engine::cortex {
namespace {
void lock() { game_function<D1_GAME_ABI int32_t()>(0x000b2a50)(); }
int32_t unlock() { return game_function<D1_GAME_ABI int32_t()>(0x000b2a60)(); }

void report(uint64_t bytes) {
    game_function<D1_GAME_ABI void(uint32_t)>(0x000c22b0)(1);
    const auto* message = &image_global<char>(0x01613903);
    const auto* name = &image_global<char>(0x012ad038);
    using Handler = D1_GAME_ABI void(int, const char*, ...);
    if (auto* handler = image_global<Handler*>(0x01a231f0)) {
        handler(0, message, name, name, bytes);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(message, name, name, bytes);
        __builtin_trap();  // The original deliberately faults on a write to address 1.
    }
}

uint16_t take_record(uint32_t access, IndexChain* chain) {
    return game_function<D1_GAME_ABI uint16_t(uint32_t, IndexChain*)>(0x000b3430)(access, chain);
}

uint64_t reuse_gap(Pool& p, uint32_t access, uint64_t size, uint16_t* index) {
    auto& t = block_table();
    auto ceiling = p.base + (fixed_sizes() ? p.region.size : p.committed);
    uint16_t next = kNoNode;
    for (auto id = p.high.tail; id != kNoNode; id = t.links()[id].previous) {
        const auto* b = t.item<Block>(id);
        const auto end = uintptr_t(b->base) + b->bytes;
        if (signed_value(ceiling - end) >= signed_value(size)) {
            *index = take_record(access, &p.high);
            if (*index == kNoNode) return 0;
            if (next == kNoNode) {
                game_function<D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t)>(0x00077410)(
                    &t, &p.high, &p.high, *index);
            } else {
                game_function<D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t, uint16_t)>(0x00077490)(
                    &t, &p.high, &p.high, *index, next);
            }
            return end;
        }
        ceiling = uintptr_t(b->base);
        next = id;
    }
    return 0;
}

void init_plain(Block* b, uint16_t owner, uint32_t access, uint8_t* memory, uint64_t bytes,
                uint32_t category, const char* name) {
    b->kind = 0;
    b->unknown_48 = 0;
    b->relocated = nullptr;
    b->moved = nullptr;
    b->peak = b->used = 0;
    b->ready = owner != kNoNode;
    b->access = access;
    b->base = memory;
    b->bytes = bytes;
    b->category = category;
    b->owner = owner;
    game_function<D1_GAME_ABI char*(char*, const char*, uint64_t)>(0x00065030)(b->name, name, sizeof(b->name));
}
}  // namespace

D1_GAME_ABI uint8_t* pool_reserve_container(uint32_t access, uint64_t bytes, uint32_t category,
                                            uint16_t* index, Block** out, const char*) {
    const auto slot = access - 1;
    const int32_t pool = slot < 10 ? image_global<int32_t>(0x015b5b60 + 4 * slot) : 0;
    const bool high = slot >= 10 || ((0x270u >> slot) & 1);
    auto& p = memory_pool(pool);
    *index = kNoNode;
    uint64_t address = 0;
    if (high && pool == 1 && p.committed) address = reuse_gap(p, access, bytes, index);
    if (address) {
        pool_category_bytes(category) += bytes;
    } else {
        const auto linear = p.high_linear;
        address = game_function<D1_GAME_ABI uint64_t(uint64_t, uint32_t, uint8_t, int32_t)>(0x000b2bd0)(
            bytes, category, high, pool);
        if (address) *index = take_record(access, high ? &p.high : &p.low);
        p.high_linear = linear;
        if (!address) {
            report(bytes);
            return nullptr;
        }
    }
    auto* memory = reinterpret_cast<uint8_t*>(address);
    if (*index == kNoNode) {
        *out = nullptr;
        game_function<D1_GAME_ABI uint8_t(uint64_t, uint64_t, uint32_t, uint8_t, int32_t)>(0x000b2f40)(
            address, bytes, category, high, pool);
        // B0338: RAX still returns the original address, even after a successful release.
    } else {
        auto* record = block_table().item<Block>(*index);
        *out = record;
        if (record) {
            game_function<D1_GAME_ABI char*(Block*, uint32_t, uint32_t, uint8_t*, uint64_t, uint32_t, uint16_t, const char*)>(
                0x000af390)(record, 0, access, memory, bytes, category, kNoNode, &image_global<char>(0x016138e1));
        }
    }
    return memory;
}
D1_FAITHFUL(000b30d0, pool_reserve_container);

namespace {
uint8_t* make_plain(uint16_t owner, uint32_t access, uint64_t size, uint32_t category,
                    const char* name, uint16_t* out) {
    const auto bytes = (size + 127) & ~uint64_t(127);
    Block* b;
    uint16_t index;
    auto* memory = game_function<decltype(pool_reserve_container)>(0x000b30d0)(access, bytes, category, &index, &b, name);
    if (memory && b) init_plain(b, owner, access, memory, bytes, category, name);
    *out = index;
    return memory;
}
}  // namespace

D1_GAME_ABI uint8_t* pool_alloc_plain_unlocked(uint16_t owner, uint32_t access, uint64_t size, uint32_t category,
                                               const char* name, uint16_t* out) {
    return make_plain(owner, access, size, category, name, out);
}
D1_FAITHFUL(000af710, pool_alloc_plain_unlocked);

D1_GAME_ABI uint8_t* pool_alloc_plain(uint16_t owner, uint32_t access, uint64_t size, uint32_t category,
                                      const char* name, uint16_t* out) {
    lock();
    // 000af600 contains the same code as 000af710 inside the lock.
    auto* memory = make_plain(owner, access, size, category, name, out);
    unlock();
    return memory;
}
D1_FAITHFUL(000af600, pool_alloc_plain);

D1_GAME_ABI int32_t pool_alloc_empty(uint32_t access, uint32_t category, const char* name, uint16_t* out) {
    lock();
    const auto index = game_function<D1_GAME_ABI uint16_t(uint32_t)>(0x000b30a0)(access);
    if (index != kNoNode) {
        if (auto* b = block_table().item<Block>(index)) init_plain(b, kNoNode, access, nullptr, 0, category, name);
    }
    *out = index;
    return unlock();
}
D1_FAITHFUL(000af810, pool_alloc_empty);

D1_GAME_ABI uint8_t pool_free_plain(uint16_t index) {
    lock();
    const auto result = game_function<D1_GAME_ABI uint8_t(uint32_t)>(0x000b34f0)(index);
    unlock();
    return result;
}
D1_FAITHFUL(000af8f0, pool_free_plain);

}  // namespace d1::engine::cortex
