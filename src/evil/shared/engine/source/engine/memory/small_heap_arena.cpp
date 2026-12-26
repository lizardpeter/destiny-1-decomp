// The other half of small_heap.cpp: build the arena, return blocks, and measure the live pieces.
// Proposed file path and names. Verified by tests/replay/verify_small_heap_arena.py.
#include <cstring>

#include "engine/memory/small_heap.h"

namespace d1::engine::small_heap {
namespace {
struct Segment {
    uint8_t* base;
    uint64_t bytes;
    Segment* next;
    uint32_t flags;
};
struct Arena {
    Heap heap;  // shared with the allocator, resize and aligned allocation
    uint64_t footprint, peak;
    uint32_t flags;
    uint8_t pad_36c[4];
    Segment segment;
    uint8_t unknown_390[0x10];
};
static_assert(offsetof(Arena, heap) == 0 && offsetof(Arena, footprint) == 0x358);
static_assert(offsetof(Arena, peak) == 0x360 && offsetof(Arena, flags) == 0x368);
static_assert(offsetof(Arena, segment) == 0x370 && sizeof(Arena) == 0x3a0);
static_assert(offsetof(Segment, bytes) == 8 && offsetof(Segment, next) == 0x10 && offsetof(Segment, flags) == 0x18);

Numbers& parameters() {
    auto& n = image_global<Numbers>(kNumbers);
    if (!n.magic) {
        n.granularity = n.page = 0x10000;
        n.map_from = uint64_t(-1);
        n.trim_at = 0x200000;
        n.flags = 4;
        const auto ticks = game_function<D1_GAME_ABI uint64_t()>(0x00069780)();
        n.magic = (ticks & ~uint64_t(15)) ^ 0x55555558;
    }
    return n;
}

uintptr_t aligned(const void* p) { return (uintptr_t(p) + 15) & ~uintptr_t(15); }

// The original follows the list even though these are all externally owned segments.
void walk_segments(const Arena* arena) {
    const volatile Segment* segment = &arena->segment;
    while ((segment = segment->next)) {}
}

void detach(Heap* heap, Chunk* p, uint64_t size) {
    if (size >= 0x100) {
        unlink_large(heap, p);
    } else if (p->fd == p->bk) {
        heap->small_map &= ~(1u << (size >> 3));
    } else {
        // Unlike unlink_small, free can remove a piece in the middle of a bin.
        p->fd->bk = p->bk;
        p->bk->fd = p->fd;
    }
}

void mark_free(Chunk* p, uint64_t size) {
    p->head = size | kPreviousInUse;
    p->at(size)->prev_foot = size;
}

using Visit = D1_GAME_ABI void (*)(void*);
}  // namespace

D1_GAME_ABI Heap* heap_create(uint8_t* base, uint64_t bytes, uint32_t /*unused*/) {
    Numbers& n = parameters();
    if (bytes <= 0x420 || bytes >= uint64_t(-0x420) - n.page) return nullptr;
    auto* first = reinterpret_cast<Chunk*>(aligned(base));
    auto* arena = static_cast<Arena*>(first->memory());
    constexpr uint64_t first_size = sizeof(Arena) + 0x20;
    game_function<D1_GAME_ABI void*(void*, int, uint64_t)>(0x012aa980)(arena, 0, first_size);  // memset
    first->head = first_size | kInUse | kPreviousInUse;
    Heap& h = arena->heap;
    h.least_address = uintptr_t(base);
    arena->segment.base = base;
    arena->footprint = arena->peak = arena->segment.bytes = bytes;
    h.magic = n.magic;
    h.release_checks = uint64_t(-1);
    arena->flags = n.flags | 4;
    for (uint32_t i = 0; i < 32; ++i) {
        Chunk* const bin = h.small_bin(i);
        bin->fd = bin->bk = bin;
    }
    h.top = first->next();
    // B0293: the minimum size check precedes alignment, so a short unaligned arena can wrap.
    h.top_size = bytes - 0x60 - (uintptr_t(h.top) - uintptr_t(base));
    h.top->head = h.top_size | kPreviousInUse;
    const uint64_t fence = 0x60;
    std::memcpy(base + bytes - fence + offsetof(Chunk, head), &fence, sizeof(fence));
    h.trim_check = n.trim_at;
    arena->segment.flags = 8;
    return &h;
}
D1_FAITHFUL(000b5940, heap_create);

D1_GAME_ABI uint64_t heap_destroy(Heap* h) {
    walk_segments(reinterpret_cast<Arena*>(h));
    return 0;
}
D1_FAITHFUL(000b5b40, heap_destroy);

D1_GAME_ABI void heap_free(Heap* h, void* memory) {
    if (!memory) return;
    Chunk* p = Chunk::of(memory);
    uint64_t size = p->size();
    Chunk* const next = p->at(size);
    if (!(p->head & kPreviousInUse)) {
        if (!(p->head & kInUse)) return;
        const uint64_t before = p->prev_foot;
        p = reinterpret_cast<Chunk*>(uintptr_t(p) - before);
        size += before;
        if (p != h->dv) {
            detach(h, p, before);
        } else if ((next->head & 3) == 3) {
            h->dv_size = size;
            next->head &= ~kPreviousInUse;
            mark_free(p, size);
            return;
        }
    }
    if (next->head & kInUse) {
        next->head &= ~kPreviousInUse;
        mark_free(p, size);
    } else if (next == h->top) {
        h->top_size += size;
        h->top = p;
        p->head = h->top_size | kPreviousInUse;
        if (p == h->dv) {
            h->dv = nullptr;
            h->dv_size = 0;
        }
        if (h->top_size > h->trim_check) {
            parameters();
            if (h->top && h->top_size > h->trim_check) h->trim_check = uint64_t(-1);
        }
        return;
    } else if (next == h->dv) {
        h->dv_size += size;
        h->dv = p;
        mark_free(p, h->dv_size);
        return;
    } else {
        size += next->size();
        detach(h, next, next->size());
        mark_free(p, size);
        if (p == h->dv) {
            h->dv_size = size;
            return;
        }
    }
    if (size < 0x100) {
        link_small(h, p, size);
    } else {
        link_large(h, p, size);
        if (--h->release_checks == 0) {
            walk_segments(reinterpret_cast<Arena*>(h));
            h->release_checks = uint64_t(-1);
        }
    }
}
D1_FAITHFUL(000b6410, heap_free);

D1_GAME_ABI uint64_t heap_walk(Heap* h, Visit visit) {
    parameters();
    if (!h->top) return 0;
    auto* arena = reinterpret_cast<Arena*>(h);
    uint64_t used = arena->footprint - 0x60 - h->top_size;
    for (auto* s = &arena->segment; s; s = s->next) {
        uintptr_t pos = aligned(s->base);
        while (pos >= uintptr_t(s->base) && pos < uintptr_t(s->base) + s->bytes) {
            auto* p = reinterpret_cast<Chunk*>(pos);
            if (p == h->top || p->head == 0xb) break;
            if ((p->head & 3) == kPreviousInUse) used -= p->size();
            else if (visit && p->memory() != h) visit(p->memory());
            pos += p->size();  // reload the size after the callback
        }
    }
    return used;
}
D1_FAITHFUL(000b6d90, heap_walk);

D1_GAME_ABI Chunk* heap_chunk(void* memory) {
    return reinterpret_cast<Chunk*>(uintptr_t(memory) - 0x20);
}
D1_FAITHFUL(000b6f30, heap_chunk);

D1_GAME_ABI uint64_t heap_footprint(const Heap* h) {
    return reinterpret_cast<const Arena*>(h)->footprint;
}
D1_FAITHFUL(000b6f40, heap_footprint);

D1_GAME_ABI uint64_t heap_usable_size(void* memory) {
    if (!memory) return 0;
    const auto* p = Chunk::of(memory);
    const auto flags = p->head & 3;
    if (flags == kPreviousInUse) return 0;
    return p->size() - (flags ? 0x20 : 0x10);
}
D1_FAITHFUL(000b6f60, heap_usable_size);

D1_GAME_ABI uint64_t heap_used(Heap* h) {
    return game_function<D1_GAME_ABI uint64_t(Heap*, Visit)>(0x000b6d90)(h, nullptr);
}
D1_FAITHFUL(000b6fa0, heap_used);

}  // namespace d1::engine::small_heap
