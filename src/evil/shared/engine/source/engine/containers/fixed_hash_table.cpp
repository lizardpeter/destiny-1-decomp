// Fixed-size table backed by one caller-owned range. Slots follow the bucket array and
// carry their payload inline. Proposed names and path; tests/replay/verify_fixed_hash_table.py.
#include <cstddef>
#include <cstring>

#include "d1/image.h"

namespace d1::engine {
namespace {
using Hash = D1_GAME_ABI uint32_t (*)(uint64_t);
using Equal = D1_GAME_ABI uint8_t (*)(uint64_t, uint64_t);

// The caller selects the payload length, including lengths that do not preserve alignment.
#pragma pack(push, 1)
struct Entry {
    uint64_t key;
    uint32_t hash;
    uint8_t unused[4];
    Entry* next;

    uint8_t* value() { return reinterpret_cast<uint8_t*>(this) + sizeof(Entry); }
};
#pragma pack(pop)
static_assert(sizeof(Entry) == 0x18 && offsetof(Entry, hash) == 8 && offsetof(Entry, next) == 0x10);

struct FixedTable {
    int32_t buckets, capacity;
    uint64_t value_size;
    Hash hash;
    Equal equal;
    uint64_t unknown_20;
    FixedTable* self;
    Entry* free_head;

    Entry** heads() { return reinterpret_cast<Entry**>(this + 1); }
};
static_assert(offsetof(FixedTable, value_size) == 8 && offsetof(FixedTable, hash) == 0x10);
static_assert(offsetof(FixedTable, equal) == 0x18 && offsetof(FixedTable, self) == 0x28);
static_assert(offsetof(FixedTable, free_head) == 0x30 && sizeof(FixedTable) == 0x38);

uint64_t storage(uint64_t size, int32_t buckets, int32_t capacity) {
    return uint64_t(buckets) * sizeof(Entry*) + uint64_t(capacity) * (sizeof(Entry) + size);
}

void reset(FixedTable* t) {
    const auto stride = sizeof(Entry) + t->value_size;
    const auto buckets = t->buckets;
    const auto entries = t->capacity;
    game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(
        t->heads(), 0, storage(t->value_size, buckets, entries));
    t->free_head = nullptr;
    auto* base = reinterpret_cast<uint8_t*>(t->heads() + buckets);
    for (int32_t i = 0; i < entries; ++i) {
        auto* node = reinterpret_cast<Entry*>(base + uint64_t(i) * stride);
        node->next = t->free_head;
        t->free_head = node;
    }
}

void copy(void* dst, const void* src, uint64_t bytes) {
    game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(dst, src, bytes);
}
}  // namespace

D1_GAME_ABI uint64_t fixed_table_bytes(uint64_t size, int32_t buckets, int32_t capacity) {
    return sizeof(FixedTable) + storage(size, buckets, capacity);
}
D1_FAITHFUL(000764c0, fixed_table_bytes);

D1_GAME_ABI void fixed_table_clear(FixedTable* t) { reset(t); }
D1_FAITHFUL(000764f0, fixed_table_clear);

D1_GAME_ABI FixedTable* fixed_table_init(uint64_t size, int32_t buckets, int32_t capacity,
                                       Hash hash, Equal equal, void* memory, uint32_t bytes) {
    const auto addr = (uintptr_t(memory) + 7) & ~uintptr_t(7);
    // B0311: subtract alignment loss in a 32-bit register before comparing to the 64-bit size.
    const auto remaining = bytes - uint32_t(addr - uintptr_t(memory));
    if (remaining < sizeof(FixedTable) + storage(size, buckets, capacity)) return nullptr;
    auto* t = reinterpret_cast<FixedTable*>(addr);
    *t = {buckets, capacity, size, hash, equal, 0, t, nullptr};
    reset(t);
    return t;
}
D1_FAITHFUL(00076570, fixed_table_init);

D1_GAME_ABI bool fixed_table_insert(FixedTable* t, uint64_t key, const void* value) {
    if (!t->free_head) return false;
    const auto hash = t->hash(key);
    const auto bucket = int32_t(hash % uint32_t(t->buckets));
    auto* node = t->free_head;
    t->free_head = node->next;
    node->key = key;
    node->hash = hash;
    copy(node->value(), value, t->value_size);
    node->next = t->heads()[bucket];
    t->heads()[bucket] = node;
    return true;
}
D1_FAITHFUL(000766a0, fixed_table_insert);

D1_GAME_ABI uint64_t fixed_table_find(FixedTable* t, uint64_t key, void* out) {
    const auto hash = t->hash(key);
    const auto bucket = int32_t(hash % uint32_t(t->buckets));
    for (auto* entry = t->heads()[bucket]; entry; entry = entry->next) {
        if (entry->hash != hash || !t->equal(key, entry->key)) continue;
        if (out) {
            auto* src = entry->value();
            const auto n = t->value_size;
            if (n < 101 && !((uintptr_t(out) | uintptr_t(src) | n) & 3)) {
                // Forward word copies are observable when an output overlaps stored data.
                auto* dst = static_cast<uint8_t*>(out);
                for (uint64_t i = 0; i < n; i += 4) {
                    uint32_t word;
                    std::memcpy(&word, src + i, 4);
                    std::memcpy(dst + i, &word, 4);
                }
            } else {
                copy(out, src, n);
            }
        }
        return entry->key;
    }
    return 0;
}
D1_FAITHFUL(00076730, fixed_table_find);

D1_GAME_ABI void fixed_table_callbacks(FixedTable* t, Hash hash, Equal equal) {
    t->hash = hash;
    t->equal = equal;
}
D1_FAITHFUL(00076800, fixed_table_callbacks);

}  // namespace d1::engine
