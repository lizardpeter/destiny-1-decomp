// 000f5f00 allocates this as "Synchronization Manager". Names for the
// different handle types are intentionally left numeric pending caller evidence.
#include <bit>
#include <cstddef>
#include <cstring>
#include "sync_record.h"
#include "d1/image.h"

namespace d1::engine {
namespace {
using namespace sync;
struct SyncQueue {
    uint8_t unknown_00;
    uint8_t pending;
    uint8_t unknown_02[22];
};
template<size_t Words>
struct SyncEntry {
    int32_t sequence;
    uint32_t result;
    uint64_t payload[Words];
};
template<size_t Words, size_t Capacity>
struct SyncTable {
    uint32_t count;
    uint32_t unknown_04;
    SyncEntry<Words> entries[Capacity];
};
struct SyncManager {
    uint8_t initialized, paused, requested, unknown_03;
    int32_t sequence;
    int32_t limit;
    uint8_t unknown_0c[4];
    uint16_t allocation;
    uint8_t unknown_12[6];
    SyncQueue queue;
    uint64_t parameter;
    SyncTable<2, 80> type1;
    SyncTable<2, 4> type2;
    SyncTable<2, 12> type3;
    SyncTable<3, 34> type4;
    SyncTable<1, 10> type5;
    SyncTable<1, 3> type6;
    uint8_t records1[80][32];
    uint8_t records2[4][32];
    uint8_t records3[12][32];
    uint8_t records4[34][168];
    uint8_t records6[3][24];
    uint32_t mask[2];  // reserved and attached thread slots
    uint64_t thread_data[32];
};
static_assert(offsetof(SyncQueue, pending) == 1 && sizeof(SyncQueue) == 0x18);
static_assert(offsetof(SyncEntry<2>, result) == 4 && offsetof(SyncEntry<2>, payload) == 8);
static_assert(sizeof(SyncEntry<1>) == 16 && sizeof(SyncEntry<2>) == 24 && sizeof(SyncEntry<3>) == 32);
static_assert(offsetof(SyncManager, sequence) == 4 && offsetof(SyncManager, limit) == 8);
static_assert(offsetof(SyncManager, queue) == 0x18 && offsetof(SyncManager, parameter) == 0x30);
static_assert(offsetof(SyncManager, type1) == 0x38 && offsetof(SyncManager, type2) == 0x7c0);
static_assert(offsetof(SyncManager, type3) == 0x828 && offsetof(SyncManager, type4) == 0x950);
static_assert(offsetof(SyncManager, type5) == 0xd98 && offsetof(SyncManager, type6) == 0xe40);
static_assert(offsetof(SyncManager, records1) == 0xe78 && offsetof(SyncManager, records2) == 0x1878);
static_assert(offsetof(SyncManager, records4) == 0x1a78 && offsetof(SyncManager, mask) == 0x3110);

static_assert(offsetof(SyncManager, records3) == 0x18f8 && offsetof(SyncManager, records6) == 0x30c8);
static_assert(offsetof(SyncManager, allocation) == 0x10 && offsetof(SyncManager, thread_data) == 0x3118);
static_assert(sizeof(SyncManager) == 0x3218);

SyncManager* manager() { return image_global<SyncManager*>(0x025d11b8); }
int32_t next_sequence(SyncManager& s) {
    const int32_t old = s.sequence;
    s.sequence = std::bit_cast<int32_t>(uint32_t(old) + 1);
    return old;
}
void flush_pending() {
    auto& queue = manager()->queue;
    if (queue.pending) game_function<D1_GAME_ABI void(SyncQueue*)>(0x000f3bd0)(&queue);
}

D1_GAME_ABI void sync_get_parameter(uint64_t* out) { *out = manager()->parameter; }
D1_FAITHFUL(000f5fd0, sync_get_parameter);

D1_GAME_ABI bool sync_manager_active() {
    const auto* s = manager();
    return s && s->initialized && !s->paused;
}
D1_FAITHFUL(000f6530, sync_manager_active);

D1_GAME_ABI void sync_flush_pending() { flush_pending(); }
D1_FAITHFUL(000f6810, sync_flush_pending);

D1_GAME_ABI int32_t sync_take_sequence() { return next_sequence(*manager()); }
D1_FAITHFUL(000f6830, sync_take_sequence);

D1_GAME_ABI bool sync_pending_after(int32_t n) {
    const auto* s = manager();
    return s->queue.pending && s->limit > n;
}
D1_FAITHFUL(000f6850, sync_pending_after);

D1_GAME_ABI void sync_mark_requested() { manager()->requested = 1; }
D1_FAITHFUL(000f6870, sync_mark_requested);

template<bool Set>
void change_bits(const int32_t* bits, int32_t count) {
    for (int32_t i = 0; i < count; ++i) {
        const int32_t bit = bits[i];
        const uint32_t value = 1u << (bit & 31);
        auto* word = &manager()->mask[bit >> 5];
        _mm_mfence();
        if constexpr (Set) __atomic_fetch_or(word, value, __ATOMIC_SEQ_CST);
        else __atomic_fetch_and(word, ~value, __ATOMIC_SEQ_CST);
    }
}
D1_GAME_ABI void sync_set_bits(const int32_t* bits, int32_t count) { change_bits<true>(bits, count); }
D1_FAITHFUL(000f6880, sync_set_bits);

D1_GAME_ABI void sync_clear_bits(const int32_t* bits, int32_t count) { change_bits<false>(bits, count); }
D1_FAITHFUL(000f6960, sync_clear_bits);

D1_GAME_ABI SyncQueue* sync_get_queue() { return &manager()->queue; }
D1_FAITHFUL(000f6b40, sync_get_queue);

template<uint32_t Type, size_t Words, size_t Capacity>
uint32_t reserve(SyncTable<Words, Capacity>& table, const uint64_t* src) {
    auto& s = *manager();
    // B0340: even a full table can advance the manager's sequence.
    const int32_t n = s.sequence <= s.limit ? next_sequence(s) : s.limit;
    if (table.count == Capacity) return UINT32_MAX;
    const uint32_t index = table.count++;
    auto& entry = table.entries[index];
    entry.sequence = n;
    if constexpr (Words == 3) entry.payload[2] = src[2];
    const uint64_t first = src[0];
    if constexpr (Words >= 2) entry.payload[1] = src[1];
    entry.payload[0] = first;
    const uint32_t handle = (uint32_t(n) << 28) | (Type << 24) | index;
    if constexpr (Type == 1 || Type == 2 || Type == 4) {
        const uint64_t parameter = src[0];
        flush_pending();
        using Submit = D1_GAME_ABI uint32_t(SyncQueue*, int32_t, uint32_t, uint64_t);
        entry.result = game_function<Submit>(0x000f33f0)(&manager()->queue, n, handle, parameter);
    }
    return handle;
}

D1_GAME_ABI uint32_t sync_register_type1(const uint64_t* src) { return reserve<1>(manager()->type1, src); }
D1_FAITHFUL(000f6b70, sync_register_type1);

D1_GAME_ABI uint32_t sync_register_type2(const uint64_t* src) { return reserve<2>(manager()->type2, src); }
D1_FAITHFUL(000f6c30, sync_register_type2);

D1_GAME_ABI uint32_t sync_register_type3(const uint64_t* src) { return reserve<3>(manager()->type3, src); }
D1_FAITHFUL(000f6d00, sync_register_type3);

D1_GAME_ABI uint32_t sync_register_type4(const uint64_t* src) { return reserve<4>(manager()->type4, src); }
D1_FAITHFUL(000f6d70, sync_register_type4);

D1_GAME_ABI uint32_t sync_register_type5(const uint64_t* src) { return reserve<5>(manager()->type5, src); }
D1_FAITHFUL(000f6e50, sync_register_type5);

D1_GAME_ABI uint32_t sync_handle_result(uint32_t handle) {
    const uint32_t index = handle & 0xffffff;
    switch ((handle >> 24) & 15) {
    case 1: return manager()->type1.entries[index].result;
    case 2: return manager()->type2.entries[index].result;
    case 4: return manager()->type4.entries[index].result;
    case 6: return manager()->type6.entries[index].result;
    default: return UINT32_MAX;
    }
}
D1_FAITHFUL(000f6ed0, sync_handle_result);

void* record_at(void* base, uint32_t handle, uintptr_t stride) {
    return reinterpret_cast<void*>(uintptr_t(base) + (handle & 0xffffff) * stride);
}
D1_GAME_ABI void* sync_record_type1(uint32_t h) { return record_at(manager()->records1, h, 32); }
D1_FAITHFUL(000f6f90, sync_record_type1);
D1_GAME_ABI void* sync_record_type3(uint32_t h) { return record_at(manager()->records3, h, 32); }
D1_FAITHFUL(000f6fc0, sync_record_type3);
D1_GAME_ABI void* sync_record_type4(uint32_t h) { return record_at(manager()->records4, h, 168); }
D1_FAITHFUL(000f6ff0, sync_record_type4);
D1_GAME_ABI void* sync_payload_type3(uint32_t h) {
    return record_at(manager()->type3.entries[0].payload, h, 24);
}
D1_FAITHFUL(000f7020, sync_payload_type3);
D1_GAME_ABI void* sync_payload_type4(uint32_t h) {
    return record_at(manager()->type4.entries[0].payload, h, 32);
}
D1_FAITHFUL(000f7040, sync_payload_type4);

void fill(void* data, int32_t c, uint64_t size) {
    game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(data, c, size);
}

D1_GAME_ABI void sync_manager_init(uint64_t parameter) {
    uint16_t id = 0xffff;
    using Alloc = D1_GAME_ABI void*(uint16_t, uint32_t, uint64_t, uint32_t, const char*, uint16_t*);
    void* raw = game_function<Alloc>(0x000af710)(0xffff, 1, 0x3280, 3, &image_global<const char>(0x01616f85), &id);
    fill(raw, 0, 0x3280);
    image_global<SyncManager*>(0x025d11b8) = reinterpret_cast<SyncManager*>((uintptr_t(raw) + 127) & ~uintptr_t(127));
    manager()->allocation = id;
    manager()->parameter = parameter;
    game_function<D1_GAME_ABI void(SyncQueue*, uint64_t)>(0x000f3380)(&manager()->queue, parameter);
    manager()->initialized = 1;
    manager()->paused = 0;
    manager()->requested = 0;
}
D1_FAITHFUL(000f5f00, sync_manager_init);

D1_GAME_ABI void sync_manager_stop() {
    if (!manager()->initialized) return;
    manager()->requested = 0;
    flush_pending();
    game_function<D1_GAME_ABI void(int32_t)>(0x000f60b0)(0);
    for (size_t i = 0; i < 2; ++i) {
        auto& word = manager()->mask[i];
        _mm_mfence();
        atomic_store_loop(word, 0);
    }
    auto* s = manager();
    fill(s->thread_data, 0, sizeof s->thread_data);
    game_function<D1_GAME_ABI void(SyncQueue*)>(0x000f3e00)(&s->queue);
    manager()->parameter = 0;
    manager()->initialized = 0;
}
D1_FAITHFUL(000f5ff0, sync_manager_stop);

D1_GAME_ABI void sync_reserve_slots(int32_t count, int32_t* out) {
    fill(out, 0xff, uint64_t(count) * 4);
    int32_t n = 0;
    for (int32_t i = 0; i < 32 && n < count; ++i) {
        const uint32_t bit = 1u << i;
        const uint32_t attached = __atomic_load_n(&manager()->mask[1], __ATOMIC_RELAXED);
        _mm_mfence();
        if (attached & bit) continue;
        const uint32_t reserved = __atomic_load_n(&manager()->mask[0], __ATOMIC_RELAXED);
        _mm_mfence();
        if (reserved & bit) continue;
        auto* word = &manager()->mask[0];
        _mm_mfence();
        // B0341: the preceding availability checks are separate from the locked OR.
        __atomic_fetch_or(word, bit, __ATOMIC_SEQ_CST);
        out[n++] = i;
    }
}
D1_FAITHFUL(000f68c0, sync_reserve_slots);

template<class T>
T& thread_field(uint64_t slot) {
    const auto base = uintptr_t(guest_thread_pointer());
    return *reinterpret_cast<T*>(base + image_global<uint64_t>(slot));
}
D1_GAME_ABI void sync_attach_thread(int32_t index, uint64_t data) {
    thread_field<int32_t>(0x01a1f220) = index;
    thread_field<uint8_t>(0x01a1f228) = 1;
    auto* word = &manager()->mask[1];
    _mm_mfence();
    __atomic_fetch_or(word, 1u << (index & 31), __ATOMIC_SEQ_CST);
    manager()->thread_data[index] = data;
}
D1_FAITHFUL(000f69a0, sync_attach_thread);

D1_GAME_ABI void sync_detach_thread(int32_t index) {
    thread_field<int32_t>(0x01a1f220) = -1;
    thread_field<uint8_t>(0x01a1f228) = 0;
    auto* word = &manager()->mask[1];
    _mm_mfence();
    __atomic_fetch_and(word, ~(1u << (index & 31)), __ATOMIC_SEQ_CST);
}
D1_FAITHFUL(000f6a10, sync_detach_thread);

D1_GAME_ABI int32_t sync_thread_slot() { return thread_field<int32_t>(0x01a1f220); }
D1_FAITHFUL(000f6ac0, sync_thread_slot);

D1_GAME_ABI bool sync_thread_attached() {
    const auto flag = thread_field<uint8_t>(0x01a1f228);
    return (flag & 1) && uint32_t(thread_field<int32_t>(0x01a1f220)) < 32;
}
D1_FAITHFUL(000f6b00, sync_thread_attached);

D1_GAME_ABI void sync_record6_init(SyncHeader* entry, uint32_t handle, uint32_t result, const void*) {
    initialize(*entry, handle, result);
}
D1_FAITHFUL(000f74c0, sync_record6_init);

// The sequence identifies the registration group. Advance activates groups
// in ascending order and rewind tears them down in descending group order.
// Both walks visit records in increasing index order within each group.
template<bool Create, uint32_t Type, auto Table, auto Records, uint64_t Start, uint64_t Stop>
void visit_group(int32_t sequence) {
    for (int32_t i = 0; i < std::bit_cast<int32_t>((manager()->*Table).count); ++i) {
        auto* s = manager();
        auto& entry = (s->*Table).entries[i];
        if (entry.sequence != sequence) continue;
        auto* record = (s->*Records)[i];
        if constexpr (Create) {
            const uint32_t h = (uint32_t(sequence) << 28) | (Type << 24) | uint32_t(i);
            if constexpr (Type == 3) {
                using Init = D1_GAME_ABI void(void*, uint32_t, const void*);
                game_function<Init>(Start)(record, h, entry.payload);
            } else {
                using Init = D1_GAME_ABI void(void*, uint32_t, uint32_t, const void*);
                game_function<Init>(Start)(record, h, entry.result, entry.payload);
            }
        } else {
            game_function<D1_GAME_ABI void(void*)>(Stop)(record);
        }
    }
}

template<bool Create>
void visit_groups(int32_t n) {
    using M = SyncManager;
    visit_group<Create, 1, &M::type1, &M::records1, 0x000f2bc0, 0x000f2c50>(n);
    visit_group<Create, 2, &M::type2, &M::records2, 0x000f4a90, 0x000f4b30>(n);
    visit_group<Create, 3, &M::type3, &M::records3, 0x000f5730, 0x000f57b0>(n);
    visit_group<Create, 4, &M::type4, &M::records4, 0x000f4ce0, 0x000f4e20>(n);
    // Type 5 has no activation or teardown pass.
    visit_group<Create, 6, &M::type6, &M::records6, 0x000f74c0, 0x000f7070>(n);
}

D1_GAME_ABI void sync_activate_groups() {
    if (manager()->limit < manager()->sequence) flush_pending();
    while (manager()->limit < manager()->sequence) {
        visit_groups<true>(manager()->limit);
        manager()->limit = std::bit_cast<int32_t>(uint32_t(manager()->limit) + 1);
    }
    auto& queue = manager()->queue;
    if (!queue.pending) game_function<D1_GAME_ABI void(SyncQueue*)>(0x000f3870)(&queue);
}
D1_FAITHFUL(000f6550, sync_activate_groups);

template<size_t Words, size_t Capacity>
void retire(SyncTable<Words, Capacity>& table, int32_t group) {
    // Only trim the suffix. The original leaves holes inside the table.
    uint32_t end = 0;
    for (int32_t i = 0; i < std::bit_cast<int32_t>(table.count); ++i) {
        if (table.entries[i].sequence == group) table.entries[i].sequence = -1;
        else end = uint32_t(i) + 1;
    }
    table.count = end;
}

D1_GAME_ABI void sync_rewind_groups(int32_t target) {
    const bool resume = target < manager()->limit && manager()->queue.pending;
    if (resume) flush_pending();
    while (target < manager()->limit) {
        const int32_t n = manager()->limit - 1;
        visit_groups<false>(n);
        manager()->limit = n;
    }
    while (target < manager()->sequence) {
        const int32_t n = manager()->sequence - 1;
        game_function<D1_GAME_ABI void(SyncQueue*, int32_t)>(0x000f3610)(&manager()->queue, n);
        auto& s = *manager();
        retire(s.type1, n);
        retire(s.type2, n);
        retire(s.type3, n);
        retire(s.type4, n);
        retire(s.type5, n);
        retire(s.type6, n);
        s.sequence = n;
    }
    if (resume) game_function<D1_GAME_ABI void()>(0x000f6550)();
}
D1_FAITHFUL(000f60b0, sync_rewind_groups);
}  // namespace
}  // namespace d1::engine
