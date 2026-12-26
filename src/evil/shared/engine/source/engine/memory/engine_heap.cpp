// Allocation and accounting for the two BlockHeaps made by memory_start.
// Proposed path and names. The two small thunks call heap_chunk and heap_usable_size.
// See tests/replay/verify_engine_heap.py.
#include "engine/memory/memory_start.h"

namespace d1::engine {
namespace {
// For a live allocation the last 16 bytes of the header do not hold free-list links.
struct LiveHeader {
    uint8_t unknown00[0x1a];
    uint16_t id;
    uint32_t unknown1c;
};
static_assert(offsetof(LiveHeader, id) == 0x1a && sizeof(LiveHeader) == 0x20);

LiveHeader* header(void* p) {
    return game_function<D1_GAME_ABI LiveHeader*(void*)>(0x000b5010)(p);
}

uint64_t usable(void* p) {
    return game_function<D1_GAME_ABI uint64_t(void*)>(0x000b4b20)(p);
}

template<class... Args>
void report(uint64_t text, Args... args) {
    const char* format = &image_global<char>(text);
    using Handler = D1_GAME_ABI void(int, const char*, ...);
    if (auto* handler = image_global<Handler*>(0x01a231f0)) {
        handler(0, format, args...);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(format, args...);
        __builtin_trap();  // The original deliberately faults on a write to address 1.
    }
}

void out_of_memory(uint64_t bytes, uint32_t id) {
    game_function<D1_GAME_ABI void(uint32_t)>(0x000c22b0)(1);
    report(0x016139dc, bytes, id);
}

bool valid(BlockHeap* h, uint64_t text) {
    if (game_function<D1_GAME_ABI bool(void*)>(0x000b4f80)(h->heap)) return true;
    report(text);
    return false;
}

void lock(BlockHeap* h) { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab110)(&h->mutex); }
void unlock(BlockHeap* h) { game_function<D1_GAME_ABI int32_t(uint64_t*)>(0x012ab120)(&h->mutex); }

void update_peak(BlockHeap* h) {
    const auto used = game_function<D1_GAME_ABI uint64_t(void*)>(0x000b4f90)(h->heap);
    if (used > h->peak) h->peak = used;
}

void* finish_alloc(BlockHeap* h, void* p, uint64_t bytes, uint32_t id, uint8_t halt) {
    if (p) {
        h->used[id] += usable(p);
        header(p)->id = static_cast<uint16_t>(id);
        update_peak(h);
    }
    unlock(h);
    if (!p && halt) out_of_memory(bytes, id);
    return p;
}
}  // namespace

D1_GAME_ABI void* engine_heap_alloc(BlockHeap* h, uint64_t bytes, uint32_t id, uint8_t halt) {
    if (!valid(h, 0x01613a75)) return nullptr;
    lock(h);
    auto* p = game_function<D1_GAME_ABI void*(void*, uint64_t)>(0x000b4fc0)(h->heap, bytes);
    return finish_alloc(h, p, bytes, id, halt);
}
D1_FAITHFUL(01009cb0, engine_heap_alloc);

D1_GAME_ABI void* engine_heap_resize(BlockHeap* h, void* old, uint64_t bytes) {
    if (!valid(h, 0x01613a54)) return nullptr;
    lock(h);
    // B0322: the header is consulted before the null check.
    const auto id = header(old)->id;
    // B0323: even on failure the old charge is removed.
    h->used[id] -= old ? usable(old) : 0;
    auto* p = game_function<D1_GAME_ABI void*(void*, void*, uint64_t)>(0x000b4ff0)(h->heap, old, bytes);
    if (p) {
        auto* tag = header(p);
        h->used[id] += usable(p);
        tag->id = id;
        update_peak(h);
    }
    unlock(h);
    if (!p) out_of_memory(bytes, id);
    return p;
}
D1_FAITHFUL(01009e00, engine_heap_resize);

D1_GAME_ABI void engine_heap_free(BlockHeap* h, void* p) {
    if (!valid(h, 0x01613a36) || !p) return;
    lock(h);
    auto* tag = header(p);
    const auto bytes = usable(p);
    h->used[tag->id] -= bytes;
    game_function<D1_GAME_ABI void(void*, void*)>(0x000b5000)(h->heap, p);
    unlock(h);
}
D1_FAITHFUL(01009f70, engine_heap_free);

D1_GAME_ABI void* engine_heap_alloc_aligned(BlockHeap* h, uint64_t bytes, uint32_t bits, uint32_t id, uint8_t halt) {
    if (!valid(h, 0x01613a0f)) return nullptr;
    lock(h);
    // SHL EAX,CL followed by MOVSXD, including the sign extension at bit 31.
    const auto alignment = static_cast<int32_t>(1u << (bits & 31));
    auto* p = game_function<D1_GAME_ABI void*(void*, uint64_t, uint64_t)>(0x000b4fd0)(h->heap, bytes, alignment);
    return finish_alloc(h, p, bytes, id, halt);
}
D1_FAITHFUL(0100a040, engine_heap_alloc_aligned);

}  // namespace d1::engine
