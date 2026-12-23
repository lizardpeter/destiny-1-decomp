// The heap of small blocks inside a piece of memory of the engine's: Doug Lea's malloc 2.8 (its mspace functions), with
// 0x20 bytes before each block and no memory of its own to ask for: when the piece is full, there is none. The names of
// fields are his; the functions' names are made up (records/names.tsv). 000b5940 makes a heap, 000b6410 frees a block.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine::small_heap {

struct Chunk {
    uint64_t prev_foot;  // the size of the block before, when that is free
    uint64_t head;       // this one's size, and kInUse, kPreviousInUse; neither: memory of its own (never made here)
    Chunk *fd, *bk;      // (from here on only in a free block) others of its size
    Chunk* child[2];     // from 0x100 bytes on: a tree by size
    Chunk* parent;
    uint32_t index;

    uint64_t size() const { return head & ~uint64_t(7); }
    Chunk* at(uint64_t offset) { return reinterpret_cast<Chunk*>(reinterpret_cast<uint8_t*>(this) + offset); }
    Chunk* next() { return at(size()); }
    void* memory() { return at(0x20); }
    static Chunk* of(void* memory) { return reinterpret_cast<Chunk*>(static_cast<uint8_t*>(memory) - 0x20); }
};
static_assert(offsetof(Chunk, child) == 0x20 && offsetof(Chunk, index) == 0x38);
constexpr uint64_t kPreviousInUse = 1, kInUse = 2, kSmallest = 0x20;
constexpr uint64_t kMostSmall = 0xd0, kTooBig = uint64_t(-0x80);

struct Heap {
    uint32_t small_map, tree_map;  // which bins hold something
    uint64_t dv_size, top_size;    // the piece cut last, and the untouched rest
    uint64_t least_address;
    Chunk *dv, *top;
    uint64_t trim_check, release_checks, magic;
    uint64_t small_bins[66];  // +0x48
    Chunk* tree_bins[32];     // +0x258

    Chunk* small_bin(uint32_t i) { return reinterpret_cast<Chunk*>(&small_bins[i * 2]); }
};
static_assert(offsetof(Heap, small_bins) == 0x48 && offsetof(Heap, tree_bins) == 0x258);

// Numbers of the library's, set when the first heap is made (or asked for).
struct Numbers {
    uint64_t magic, page, granularity, map_from, trim_at;
    uint32_t flags;
};
constexpr uint64_t kNumbers = 0x01afa898;

D1_GAME_ABI void* heap_alloc(Heap* h, uint64_t bytes);                           // 000b5b60
D1_GAME_ABI void* heap_resize(Heap* h, void* memory, uint64_t bytes);            // 000b69e0
D1_GAME_ABI void* heap_alloc_aligned(Heap* h, uint64_t align, uint64_t bytes);  // 000b6b70

inline uint64_t padded(uint64_t bytes) { return (bytes + 0x2f) & ~uint64_t(0xf); }
inline uint32_t lowest(uint32_t bits) { return uint32_t(__builtin_ctz(bits)); }
inline uint32_t above(uint32_t bit) { return bit << 1 | -(bit << 1); }  // the bits over that one
inline uint32_t tree_index(uint64_t size) {
    const uint32_t x = uint32_t(size >> 8);
    if (x == 0) return 0;
    if (x > 0xffff) return 31;
    const uint32_t k = 31u - uint32_t(__builtin_clz(x));
    return k * 2 + uint32_t(size >> (k + 7) & 1);
}
inline uint64_t tree_bits(uint64_t size, uint32_t index) { return size << (index == 31 ? 0 : 63 - (index / 2 + 6)); }

inline void* whole(Chunk* p, uint64_t size) {  // all of the free piece is taken
    p->head = size | kInUse | kPreviousInUse;
    p->at(size)->head |= kPreviousInUse;
    return p->memory();
}
inline Chunk* cut(Chunk* p, uint64_t size, uint64_t rest) {  // the rest, free
    p->head = size | kInUse | kPreviousInUse;
    Chunk* const r = p->at(size);
    r->head = rest | kPreviousInUse;
    r->at(rest)->prev_foot = rest;
    return r;
}
inline void link_small(Heap* h, Chunk* p, uint64_t size) {
    const uint32_t i = uint32_t(size >> 3);
    Chunk* const b = h->small_bin(i);
    Chunk* f = b;
    if (h->small_map >> (i & 31) & 1) f = b->fd;
    else h->small_map |= 1u << (i & 31);
    b->fd = p, f->bk = p, p->fd = f, p->bk = b;
}
inline void link_large(Heap* h, Chunk* x, uint64_t size) {
    const uint32_t i = tree_index(size);
    x->index = i, x->child[0] = x->child[1] = nullptr;
    if (!(h->tree_map >> i & 1)) {
        h->tree_map |= 1u << i;
        h->tree_bins[i] = x;
        x->parent = reinterpret_cast<Chunk*>(&h->tree_bins[i]), x->fd = x->bk = x;
        return;
    }
    uint64_t bits = tree_bits(size, i);
    for (Chunk* t = h->tree_bins[i];;) {
        if (t->size() == size) {
            Chunk* const f = t->fd;
            t->fd = f->bk = x;
            x->fd = f, x->bk = t, x->parent = nullptr;
            return;
        }
        Chunk*& c = t->child[bits >> 63];
        bits <<= 1;
        if (!c) {
            c = x, x->parent = t, x->fd = x->bk = x;
            return;
        }
        t = c;
    }
}
inline void unlink_small(Heap* h, Chunk* p, uint32_t i) {  // p is its bin's first
    Chunk *const b = h->small_bin(i), *const f = p->fd;
    if (b == f) h->small_map &= ~(1u << i);
    else b->fd = f, f->bk = b;
}
inline void unlink_large(Heap* h, Chunk* x) {
    Chunk *const up = x->parent, *r;
    if (x->bk != x) {
        r = x->bk;
        x->fd->bk = r, r->fd = x->fd;
    } else {
        Chunk** from = &x->child[1];
        if (!(r = *from)) from = &x->child[0], r = *from;
        if (r) {
            for (;;) {
                Chunk** deeper = &r->child[1];
                if (!*deeper) deeper = &r->child[0];
                if (!*deeper) break;
                r = *(from = deeper);
            }
            *from = nullptr;
        }
    }
    if (!up) return;
    if (x == h->tree_bins[x->index]) {
        if (!(h->tree_bins[x->index] = r)) h->tree_map &= ~(1u << (x->index & 31));
    } else {
        up->child[up->child[0] != x] = r;
    }
    if (!r) return;
    r->parent = up;
    for (int i = 0; i < 2; ++i)
        if (Chunk* const c = x->child[i]) r->child[i] = c, c->parent = r;
}
inline void replace_dv(Heap* h, Chunk* p, uint64_t size) {
    if (h->dv_size) link_small(h, h->dv, h->dv_size);
    h->dv_size = size, h->dv = p;
}
inline Chunk* leftmost(Chunk* t) { return t->child[0] ? t->child[0] : t->child[1]; }

inline void* take_large_for_small(Heap* h, uint64_t size) {
    Chunk* v = h->tree_bins[lowest(h->tree_map)];
    uint64_t rest = v->size() - size;
    for (Chunk* t = v; (t = leftmost(t));)
        if (t->size() - size < rest) rest = t->size() - size, v = t;
    unlink_large(h, v);
    if (rest < kSmallest) return whole(v, rest + size);
    replace_dv(h, cut(v, size, rest), rest);
    return v->memory();
}
inline void* take_large(Heap* h, uint64_t size) {
    Chunk *v = nullptr, *t;
    uint64_t rest = -size;
    const uint32_t i = tree_index(size);
    if ((t = h->tree_bins[i])) {
        uint64_t bits = tree_bits(size, i);
        for (Chunk* bigger = nullptr;;) {
            const uint64_t left = t->size() - size;
            if (left < rest) {
                v = t;
                if (!(rest = left)) break;
            }
            Chunk* const right = t->child[1];
            t = t->child[bits >> 63];
            if (right && right != t) bigger = right;
            if (!t) {
                t = bigger;
                break;
            }
            bits <<= 1;
        }
    }
    if (!t && !v)
        if (const uint32_t bins = above(1u << i) & h->tree_map) t = h->tree_bins[lowest(bins)];
    for (; t; t = leftmost(t))
        if (t->size() - size < rest) rest = t->size() - size, v = t;
    if (!v || rest >= h->dv_size - size) return nullptr;
    unlink_large(h, v);
    if (rest < kSmallest) return whole(v, rest + size);
    Chunk* const r = cut(v, size, rest);
    rest < 0x100 ? link_small(h, r, rest) : link_large(h, r, rest);
    return v->memory();
}

// `none` is what happens when there is no room; the console's sets errno, which nobody reads.
template <class None>
void* alloc_with(Heap* h, uint64_t bytes, None none) {
    uint64_t size = uint64_t(-1);
    if (bytes <= kMostSmall) {
        size = padded(bytes);
        uint32_t i = uint32_t(size >> 3);
        const uint32_t bits = h->small_map >> (i & 31);
        if (bits & 3) {  // its own size, or the next
            i += ~bits & 1;
            Chunk* const p = h->small_bin(i)->fd;
            unlink_small(h, p, i);
            return whole(p, i << 3);
        }
        if (size > h->dv_size) {
            if (bits) {
                i = lowest(bits << (i & 31) & above(1u << (i & 31)));
                Chunk* const p = h->small_bin(i)->fd;
                unlink_small(h, p, i);
                const uint64_t rest = (uint64_t(i) << 3) - size;
                if (rest < kSmallest) return whole(p, uint64_t(i) << 3);
                replace_dv(h, cut(p, size, rest), rest);
                return p->memory();
            }
            if (h->tree_map) return take_large_for_small(h, size);
        }
    } else if (bytes < kTooBig) {
        size = padded(bytes);
        if (h->tree_map)
            if (void* const p = take_large(h, size)) return p;
    }
    if (size <= h->dv_size) {
        Chunk* const p = h->dv;
        const uint64_t all = h->dv_size, rest = all - size;
        if (rest < kSmallest) {
            h->dv_size = 0, h->dv = nullptr;
            return whole(p, all);
        }
        h->dv = cut(p, size, rest), h->dv_size = rest;
        return p->memory();
    }
    if (size < h->top_size) {
        Chunk* const p = h->top;
        h->top_size -= size;
        h->top = p->at(size);
        h->top->head = h->top_size | kPreviousInUse;
        p->head = size | kInUse | kPreviousInUse;
        return p->memory();
    }
    none();
    return nullptr;
}

inline void* heap_alloc_call(Heap* h, uint64_t bytes) { return game_function<D1_GAME_ABI void*(Heap*, uint64_t)>(0x000b5b60)(h, bytes); }
inline void heap_free_call(Heap* h, void* p) { game_function<D1_GAME_ABI void(Heap*, void*)>(0x000b6410)(h, p); }

template <class None>
void* resize_with(Heap* h, void* memory, uint64_t bytes, None none) {
    if (!memory) return heap_alloc_call(h, bytes);
    if (bytes >= kTooBig) {
        none();
        return nullptr;
    }
    Chunk* const p = Chunk::of(memory);
    const uint64_t old = p->size(), size = padded(bytes);
    const auto keep = [&] { p->head = (p->head & kPreviousInUse) | size | kInUse; };
    if (!(p->head & 3)) {
        if (size >= 0x100 && old >= (size | 8) && old - size <= image_global<Numbers>(kNumbers).granularity * 2) return memory;
    } else if (old >= size) {
        const uint64_t rest = old - size;
        if (rest < kSmallest) return memory;
        keep();
        p->at(size)->head = rest | kInUse | kPreviousInUse;
        p->at(old)->head |= kPreviousInUse;
        heap_free_call(h, p->at(size)->memory());
        return memory;
    } else if (p->at(old) == h->top && old + h->top_size > size) {
        const uint64_t rest = old + h->top_size - size;
        keep();
        p->at(size)->head = rest | kPreviousInUse;
        h->top = p->at(size), h->top_size = rest;
        return memory;
    }
    void* const moved = heap_alloc_call(h, bytes);
    if (!moved) return nullptr;
    const uint64_t held = old - (p->head & 3 ? 0x20 : 0x10);
    game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aa7c0)(moved, memory, held < bytes ? held : bytes);  // memcpy
    heap_free_call(h, memory);
    return moved;
}

template <class None>
void* alloc_aligned_with(Heap* h, uint64_t align, uint64_t bytes, None none) {
    if (align <= 0x10) return heap_alloc_call(h, bytes);
    if (align < kSmallest) align = kSmallest;
    if (align & (align - 1)) {
        uint64_t a = kSmallest;
        while (a < align) a *= 2;
        align = a;
    }
    if (bytes >= uint64_t(-0x80) - align) {
        if (h) none();
        return nullptr;
    }
    const uint64_t size = padded(bytes);
    void* const memory = heap_alloc_call(h, size + align);
    if (!memory) return nullptr;
    Chunk* p = Chunk::of(memory);
    void *before = nullptr, *after = nullptr;
    if (reinterpret_cast<uint64_t>(memory) % align) {
        // the place in it that is aligned and leaves room for a free block before it
        auto* q = Chunk::of(reinterpret_cast<void*>((reinterpret_cast<uint64_t>(memory) + align - 1) & -align));
        if (uint64_t(q) - uint64_t(p) < kSmallest) q = q->at(align);
        const uint64_t skipped = uint64_t(q) - uint64_t(p), left = p->size() - skipped;
        if (!(p->head & 3)) {
            q->prev_foot = p->prev_foot + skipped, q->head = left;
        } else {
            q->head = (q->head & kPreviousInUse) | left | kInUse;
            q->at(left)->head |= kPreviousInUse;
            p->head = (p->head & kPreviousInUse) | skipped | kInUse;
            p->at(skipped)->head |= kPreviousInUse;
            before = memory;
        }
        p = q;
    }
    if (p->head & 3) {
        const uint64_t all = p->size();
        if (all > size + kSmallest) {
            p->head = (p->head & kPreviousInUse) | size | kInUse;
            p->at(size)->head = (all - size) | kInUse | kPreviousInUse;
            p->at(all)->head |= kPreviousInUse;
            after = p->at(size)->memory();
        }
    }
    if (before) heap_free_call(h, before);
    if (after) heap_free_call(h, after);
    return p->memory();
}

}  // namespace d1::engine::small_heap
