// Linked, relocatable blocks from the index heap (000b10f0). Proposed path and names.
// See tests/replay/verify_index_heap_ops.py for the header, callback and cursor contracts.
#include "index_heap.h"

namespace d1::engine::cortex {
namespace {
uint64_t absent() { return image_global<uint64_t>(0x01ad4f48); }

void report(uint64_t text) {
    const auto* msg = &image_global<char>(text);
    using Handler = D1_GAME_ABI void(int, const char*, ...);
    if (auto* handler = image_global<Handler*>(0x01a231f0)) {
        handler(0, msg);
    } else {
        game_function<D1_GAME_ABI void(const char*, ...)>(0x0005c750)(msg);
        __builtin_trap();  // The original deliberately faults on a write to address 1.
    }
}

uint64_t position(const IndexHeap* h, const IndexBlock* b) {
    return uintptr_t(b) - uintptr_t(h->block.base);
}

uint64_t after(const IndexHeap* h, uint64_t offset) {
    return offset == absent() ? 0x10 : offset + h->at(offset)->size();
}

uint64_t capacity(const IndexHeap* h) { return h->block.bytes - h->reserved; }
uint64_t rounded_used(const IndexHeap* h) { return (h->block.used + 127) & ~uint64_t(127); }

void before(IndexHeap* h, IndexBlock* b, uint64_t bytes = sizeof(IndexBlock)) {
    if (h->before_write) h->before_write(b, bytes);
}
void finish(IndexHeap* h, IndexBlock* b, uint64_t bytes = sizeof(IndexBlock)) {
    if (h->after_write) h->after_write(b, bytes);
}
}  // namespace

D1_GAME_ABI void index_heap_link(IndexHeap* h, uint64_t previous, uint64_t next, IndexBlock* b, uint64_t bytes) {
    const auto offset = position(h, b);
    before(h, b);
    *b = {uint32_t(bytes & 0x0fffffff), 0, 0, next, previous};
    auto* left = previous == absent() ? nullptr : h->at(previous);
    auto* right = next == absent() ? nullptr : h->at(next);
    if (left) {
        before(h, left);
        if (h->hint == previous) h->hint = offset;
        left->next = offset;
        finish(h, left);
    } else {
        h->head = h->hint = offset;
    }
    if (right) {
        before(h, right);
        right->previous = offset;
        finish(h, right);
    } else {
        h->tail = offset;
    }
    finish(h, b);
}
D1_FAITHFUL(000b0f60, index_heap_link);

D1_GAME_ABI void index_heap_unlink(IndexHeap* h, uint64_t offset) {
    auto* b = h->at(offset);
    // Unlike the insertion path this tests the links against zero directly.
    if (b->previous) {
        auto* left = h->at(b->previous);
        if (left->next != offset) report(0x01613727);
        before(h, left);
        left->next = b->next;
        finish(h, left);
    } else {
        if (h->head != offset) report(0x0161375d);
        h->head = b->next;
    }
    if (b->next) {
        auto* right = h->at(b->next);
        if (right->previous != offset) report(0x0161378a);
        before(h, right);
        right->previous = b->previous;
        finish(h, right);
    } else {
        if (h->tail != offset) report(0x016137bc);
        h->tail = b->previous;
    }
}
D1_FAITHFUL(000b10f0, index_heap_unlink);

namespace {
IndexBlock* insert(IndexHeap* h, uint64_t left, uint64_t right, uint64_t at, uint64_t size) {
    auto* b = h->at(at);
    game_function<decltype(index_heap_link)>(0x000b0f60)(h, left, right, b, size);
    return b;
}

IndexBlock* append(IndexHeap* h, uint64_t size) {
    const auto tail = h->tail;
    const auto at = after(h, tail);
    const auto base = uintptr_t(h->block.base);
    if (base + at + size > base + capacity(h)) return nullptr;
    return insert(h, tail, absent(), at, size);
}

IndexBlock* find_space(IndexHeap* h, uint64_t size) {
    if (auto* b = append(h, size)) return b;
    const auto head = h->head;
    const auto base = uintptr_t(h->block.base);
    const auto limit = head == absent() ? capacity(h) : head;
    if (base + size + 0x10 <= base + limit) return insert(h, absent(), head, 0x10, size);

    auto left = h->hint ? h->hint : head;
    while (left != absent()) {
        const auto next = h->at(left)->next;
        if (next == absent()) break;
        const auto at = after(h, left);
        if (base + at + size <= base + next) return insert(h, left, next, at, size);
        left = next;
    }
    if (!h->compact_on_failure) return nullptr;
    game_function<D1_GAME_ABI uint64_t(IndexHeap*)>(0x000b00c0)(h);
    return append(h, size);
}

void grow_heap(IndexHeap* h, uint64_t bytes) {
    auto& region = h->region;
    const auto remaining = region.size - region.low_committed - region.high_committed;
    // B0327: the growth request excludes the header and the arena's initial 16 bytes.
    const auto extra = (bytes + 0xffff) & ~uint64_t(0xffff);
    if (int64_t(remaining) < int64_t(extra)) return;
    if (!game_function<decltype(region_commit)>(0x000b4630)(&region, extra, false)) return;
    h->block.bytes += extra;
    if (h->grown) h->grown(h->block.base, h->block.bytes);
}
}  // namespace

D1_GAME_ABI uint64_t index_heap_allocate(IndexHeap* h, uint64_t bytes, uint64_t, uint32_t tag, uint32_t category) {
    const auto size = (bytes + h->header() + 15) & ~uint64_t(15);
    const auto failure = absent();
    auto* b = find_space(h, size);
    if (!b && h->grow) {
        grow_heap(h, bytes);
        b = append(h, size);
    }
    if (!b) return failure;

    const auto width = h->header();
    before(h, b, width);
    b->tag = tag;
    h->block.used += b->size();
    if (int64_t(h->block.used) > int64_t(capacity(h))) report(0x016137e5);
    if (int64_t(h->block.used) >= int64_t(h->block.peak)) h->block.peak = h->block.used;
    if (h->wide_header) {
        auto* extra = reinterpret_cast<IndexExtra*>(b + 1);
        extra->description = nullptr;
        extra->unknown08 = 0;
        extra->category_flags = category << 24;
        extra->stamp = game_function<D1_GAME_ABI uint32_t()>(0x000697a0)();
    }
    finish(h, b, width);
    return position(h, b) + width;
}
D1_FAITHFUL(000b1300, index_heap_allocate);

D1_GAME_ABI IndexBlock* index_heap_pack_one(IndexHeap* h, IndexBlock* b) {
    auto offset = position(h, b);
    const auto payload = offset + h->header();
    auto* left = b->previous == absent() ? nullptr : h->at(b->previous);
    auto* right = b->next == absent() ? nullptr : h->at(b->next);
    auto* dest = h->at(after(h, b->previous));
    if (uintptr_t(b) > uintptr_t(dest)) {
        game_function<D1_GAME_ABI void*(void*, const void*, uint64_t)>(0x012aaab0)(dest, b, b->size());
        b = dest;
        offset = position(h, b);
        if (left) left->next = offset;
        else h->head = offset;
        if (right) right->previous = offset;
        else h->tail = offset;
        if (h->block.moved) h->block.moved(b->tag, b->size(), offset + h->header(), payload);
    }
    // B0328: only a hint at the predecessor advances. A hint at the old position stays stale.
    if (h->hint == b->previous) h->hint = offset;
    return b;
}
D1_FAITHFUL(000b1700, index_heap_pack_one);

D1_GAME_ABI void index_heap_reset(IndexHeap* h) {
    h->head = h->tail = h->cursor = h->hint = absent();
    h->blocks_moved = 0;
    h->reserved = h->unknown_b0 = h->bytes_moved = h->pending = 0;
    h->describe = nullptr;
    h->grown = h->after_write = h->before_write = nullptr;
    h->block.used = 0x10;
}
D1_FAITHFUL(000b1850, index_heap_reset);

D1_GAME_ABI uint64_t index_heap_alloc(IndexHeap* h, uint64_t bytes) {
    return game_function<decltype(index_heap_allocate)>(0x000b1300)(h, bytes, 0, 0, 0);
}
D1_FAITHFUL(000b18f0, index_heap_alloc);

D1_GAME_ABI uint64_t index_heap_alloc_tagged(IndexHeap* h, uint64_t bytes, uint32_t tag) {
    return game_function<decltype(index_heap_allocate)>(0x000b1300)(h, bytes, tag, tag, 0);
}
D1_FAITHFUL(000b1900, index_heap_alloc_tagged);

D1_GAME_ABI uint64_t index_heap_alloc_tagged_ex(IndexHeap* h, uint64_t bytes, uint64_t arg, uint32_t tag) {
    return game_function<decltype(index_heap_allocate)>(0x000b1300)(h, bytes, arg, tag, 0);
}
D1_FAITHFUL(000b1920, index_heap_alloc_tagged_ex);

D1_GAME_ABI uint64_t index_heap_alloc_category(IndexHeap* h, uint64_t bytes, uint64_t arg, uint32_t category) {
    return game_function<decltype(index_heap_allocate)>(0x000b1300)(h, bytes, arg, 0, category);
}
D1_FAITHFUL(000b1930, index_heap_alloc_category);

D1_GAME_ABI void index_heap_free(IndexHeap* h, uint64_t payload) {
    const auto offset = payload - h->header();
    auto* b = h->at(offset);
    h->block.used -= b->size();
    if (int64_t(h->block.used) < 0) report(0x0161380d);
    const bool immediate = h->immediate_free != 0;
    if (immediate) {
        if (h->cursor == offset) h->cursor = b->next;
    } else {
        h->pending += b->size();
        if (int64_t(h->pending + h->block.used) > int64_t(capacity(h))) report(0x01613838);
        if (!h->cursor || int64_t(h->cursor) > int64_t(offset)) h->cursor = offset;
    }
    if (h->hint && int64_t(h->hint) >= int64_t(offset)) h->hint = b->previous;
    if (immediate) {
        game_function<decltype(index_heap_unlink)>(0x000b10f0)(h, offset);
    } else {
        before(h, b);
        b->size_flags |= 0x10000000;
        b->tag = game_function<D1_GAME_ABI uint32_t()>(0x000dcf10)();
        finish(h, b);
    }
}
D1_FAITHFUL(000b1950, index_heap_free);

D1_GAME_ABI uint64_t index_heap_tail_room(const IndexHeap* h) {
    return capacity(h) - after(h, h->tail);
}
D1_FAITHFUL(000b1b60, index_heap_tail_room);

D1_GAME_ABI uint64_t index_heap_constant_32() { return 0x20; }
D1_FAITHFUL(000b1ba0, index_heap_constant_32);

D1_GAME_ABI uint64_t index_heap_pack(IndexHeap* h, int32_t limit, int64_t byte_limit) {
    uint64_t next = h->cursor;
    if (next) h->cursor = 0;
    else next = h->hint ? h->hint : h->head;
    h->blocks_moved = 0;
    h->bytes_moved = 0;
    int32_t visited = 0;
    while (next != absent()) {
        if (limit != -1 && visited >= limit) break;
        if (byte_limit != -1 && int64_t(h->bytes_moved) >= byte_limit) break;
        auto* b = h->at(next);
        auto* dest = game_function<decltype(index_heap_pack_one)>(0x000b1700)(h, b);
        next = dest->next;
        if (dest != b) {
            ++h->blocks_moved;
            h->bytes_moved += dest->size();
        }
        if (limit != -1) ++visited;
    }
    h->cursor = next;
    return rounded_used(h);
}
D1_FAITHFUL(000b1c00, index_heap_pack);

D1_GAME_ABI uint64_t index_heap_pack_all(IndexHeap* h) {
    if (h->block.moved) {
        h->cursor = 0;
        game_function<decltype(index_heap_pack)>(0x000b1c00)(h, -1, -1);
    }
    return rounded_used(h);
}
D1_FAITHFUL(000b1bb0, index_heap_pack_all);

D1_GAME_ABI const char* allocation_category_name(uint32_t index) {
    struct Category { uint64_t unknown; const char* name; };
    return image_global<Category>(0x019052b0 + uint64_t(index) * sizeof(Category)).name;
}
D1_FAITHFUL(000b5640, allocation_category_name);

namespace {
struct Output {
    struct Methods {
        void* unknown[2];
        using Write = D1_GAME_ABI void(Output*, const char*, ...);
        Write* write;
    };
    Methods* methods;
};
}  // namespace

D1_GAME_ABI void index_heap_dump(IndexHeap* h, uint8_t mode, Output* out) {
    if (!out || mode != 1 || !h->block.used) return;
    for (auto p = h->head; p != absent();) {
        auto* b = h->at(p);
        uint32_t category = 0;
        const char* name = nullptr;
        if (h->describe) {
            h->describe(b + 1, &category, &name);
        } else if (h->wide_header) {
            auto* extra = reinterpret_cast<IndexExtra*>(b + 1);
            name = extra->description;
            category = extra->category_flags >> 24;
        }
        if (!name) name = &image_global<char>(0x01613882);
        auto* data = reinterpret_cast<uint8_t*>(b) + h->header();
        const auto bytes = b->size();
        auto* write = out->methods->write;
        const auto* owner = game_function<D1_GAME_ABI const char*(IndexHeap*)>(0x000af420)(h);
        const auto* type = game_function<decltype(allocation_category_name)>(0x000b5640)(category);
        write(out, &image_global<char>(0x01613865), name, bytes, data, owner, type, b->tag);
        p = b->next;
    }
}
D1_FAITHFUL(000b1e00, index_heap_dump);

D1_GAME_ABI void index_heap_set_description_callback(IndexHeap* h, IndexHeap::Describe* fn) { h->describe = fn; }
D1_FAITHFUL(000b1fb0, index_heap_set_description_callback);

}  // namespace d1::engine::cortex
