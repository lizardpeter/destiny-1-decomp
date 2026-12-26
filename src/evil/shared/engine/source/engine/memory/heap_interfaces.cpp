// Entry points for a heap in a pool, the unguarded heap handle inside BlockHeap, and the
// main and scratch heaps. Proposed path and names; tests/replay/verify_heap_interfaces.py.
#include "pool_block.h"

namespace d1::engine::cortex {
using small_heap::Heap;
namespace {
struct Handle {
    Heap* heap;
    uint64_t bytes;
};
static_assert(offsetof(Handle, bytes) == 8 && sizeof(Handle) == sizeof(BlockHeap::heap));
struct ScratchBuffer {
    uint64_t bytes;
    void* memory;
};
static_assert(offsetof(ScratchBuffer, memory) == 8);

Heap* create(void* base, uint64_t bytes) {
    return game_function<D1_GAME_ABI Heap*(void*, uint64_t, uint32_t)>(0x000b5940)(base, bytes, 0);
}
uint64_t usable(void* memory) {
    return game_function<D1_GAME_ABI uint64_t(void*)>(0x000b6f60)(memory);
}
void set_used(HeapBlock* b, uint64_t used) {
    game_function<D1_GAME_ABI void(Block*, uint64_t)>(0x000af4b0)(&b->block, used);
}
void* charge(HeapBlock* b, void* p) {
    if (p) {
        const auto before = b->block.used;
        set_used(b, before + 0x20 + usable(p));
    }
    return p;
}
void* aligned(Heap* h, uint64_t bytes, uint64_t align) {
    return game_function<D1_GAME_ABI void*(Heap*, uint64_t, uint64_t)>(0x000b6b70)(h, align, bytes);
}
void* resize(Heap* h, void* old, uint64_t bytes) {
    return game_function<D1_GAME_ABI void*(Heap*, void*, uint64_t)>(0x000b69e0)(h, old, bytes);
}
}  // namespace

D1_GAME_ABI void pool_heap_reset(HeapBlock* b) {
    auto* base = b->block.base;
    const auto bytes = game_function<D1_GAME_ABI uint64_t(Heap*)>(0x000b6f40)(b->heap);
    game_function<D1_GAME_ABI uint64_t(Heap*)>(0x000b5b40)(b->heap);
    b->heap = create(base, bytes);
    b->block.ready = 1;
    set_used(b, game_function<D1_GAME_ABI uint64_t(Block*)>(0x000b0020)(&b->block));
}
D1_FAITHFUL(000b0a30, pool_heap_reset);

D1_GAME_ABI void* pool_heap_alloc(HeapBlock* b, uint64_t bytes) {
    return charge(b, small_heap::heap_alloc_call(b->heap, bytes));
}
D1_FAITHFUL(000b0aa0, pool_heap_alloc);

D1_GAME_ABI void* pool_heap_alloc_aligned(HeapBlock* b, uint64_t bytes, uint64_t align) {
    return charge(b, aligned(b->heap, bytes, align));
}
D1_FAITHFUL(000b0af0, pool_heap_alloc_aligned);

D1_GAME_ABI void* pool_heap_resize(HeapBlock* b, void* old, uint64_t bytes) {
    const auto was = usable(old);
    void* p = resize(b->heap, old, bytes);
    const auto remaining = b->block.used - was;
    // B0297: a null result is accounted as a release, even if the resize failed.
    set_used(b, p ? remaining + usable(p) : remaining - 0x20);
    return p;
}
D1_FAITHFUL(000b0b50, pool_heap_resize);

D1_GAME_ABI void pool_heap_free(HeapBlock* b, void* p) {
    const auto was = usable(p);
    small_heap::heap_free_call(b->heap, p);
    set_used(b, b->block.used - was - 0x20);  // B0298: the header is charged back even for null.
}
D1_FAITHFUL(000b0bd0, pool_heap_free);

D1_GAME_ABI uint64_t pool_heap_usable_size(HeapBlock*, void* p) { return usable(p); }
D1_FAITHFUL(000b0c60, pool_heap_usable_size);

D1_GAME_ABI void heap_handle_clear(Handle* h) {
    h->bytes = 0;
    h->heap = nullptr;
}
D1_FAITHFUL(000b4f20, heap_handle_clear);

D1_GAME_ABI void heap_handle_init(Handle* h, uint64_t bytes, const char* /*name*/) {
    if (!bytes) return;
    void* memory = game_function<D1_GAME_ABI void*(uint64_t, uint32_t)>(0x000b48f0)(bytes, 1);
    h->heap = create(memory, bytes);
    h->bytes = bytes;
}
D1_FAITHFUL(000b4f30, heap_handle_init);

D1_GAME_ABI bool heap_handle_ready(const Handle* h) { return h->heap != nullptr; }
D1_FAITHFUL(000b4f80, heap_handle_ready);

D1_GAME_ABI uint64_t heap_handle_used(const Handle* h) {
    return game_function<D1_GAME_ABI uint64_t(Heap*)>(0x000b6fa0)(h->heap);
}
D1_FAITHFUL(000b4f90, heap_handle_used);

D1_GAME_ABI void* heap_handle_alloc(Handle* h, uint64_t bytes) {
    return small_heap::heap_alloc_call(h->heap, bytes);
}
D1_FAITHFUL(000b4fc0, heap_handle_alloc);

D1_GAME_ABI void* heap_handle_alloc_aligned(Handle* h, uint64_t bytes, uint64_t align) {
    return aligned(h->heap, bytes, align);
}
D1_FAITHFUL(000b4fd0, heap_handle_alloc_aligned);

D1_GAME_ABI void* heap_handle_resize(Handle* h, void* old, uint64_t bytes) {
    return resize(h->heap, old, bytes);
}
D1_FAITHFUL(000b4ff0, heap_handle_resize);

D1_GAME_ABI void heap_handle_free(Handle* h, void* p) { small_heap::heap_free_call(h->heap, p); }
D1_FAITHFUL(000b5000, heap_handle_free);

namespace {
void* alloc_block(uint64_t va, uint64_t bytes, uint32_t id) {
    return game_function<D1_GAME_ABI void*(BlockHeap*, uint64_t, uint32_t, uint8_t)>(0x01009cb0)(
        &image_global<BlockHeap>(va), bytes, id, 1);
}
void free_block(uint64_t va, void* p) {
    game_function<D1_GAME_ABI void(BlockHeap*, void*)>(0x01009f70)(&image_global<BlockHeap>(va), p);
}
}  // namespace

D1_GAME_ABI void* main_heap_alloc(uint64_t bytes, uint32_t id) {
    return alloc_block(kMainBlockHeap, bytes, id);
}
D1_FAITHFUL(000b4bd0, main_heap_alloc);

D1_GAME_ABI void main_heap_free(void* p) { free_block(kMainBlockHeap, p); }
D1_FAITHFUL(000b4c00, main_heap_free);

D1_GAME_ABI void* scratch_heap_alloc(uint64_t bytes, uint32_t id) {
    return alloc_block(kScratchBlockHeap, bytes, id);
}
D1_FAITHFUL(000b4d00, scratch_heap_alloc);

D1_GAME_ABI void* scratch_heap_resize(void* old, uint64_t bytes) {
    return game_function<D1_GAME_ABI void*(BlockHeap*, void*, uint64_t)>(0x01009e00)(
        &image_global<BlockHeap>(kScratchBlockHeap), old, bytes);
}
D1_FAITHFUL(000b4d20, scratch_heap_resize);

D1_GAME_ABI void scratch_heap_free(void* p) { free_block(kScratchBlockHeap, p); }
D1_FAITHFUL(000b4d40, scratch_heap_free);

D1_GAME_ABI void* scratch_heap_alloc_aligned(uint64_t bytes, uint32_t alignment_bits, uint32_t id) {
    return game_function<D1_GAME_ABI void*(BlockHeap*, uint64_t, uint32_t, uint32_t, uint8_t)>(0x0100a040)(
        &image_global<BlockHeap>(kScratchBlockHeap), bytes, alignment_bits, id, 1);
}
D1_FAITHFUL(000b4d60, scratch_heap_alloc_aligned);

D1_GAME_ABI void scratch_buffer_init(ScratchBuffer* buf, uint64_t bytes, uint32_t id) {
    buf->memory = game_function<D1_GAME_ABI void*(uint64_t, uint32_t, uint32_t)>(0x000b4d60)(bytes, 7, id);
    buf->bytes = bytes;
}
D1_FAITHFUL(000b54b0, scratch_buffer_init);

D1_GAME_ABI void scratch_buffer_release(ScratchBuffer* buf) {
    game_function<D1_GAME_ABI void(void*)>(0x000b4d40)(buf->memory);
}
D1_FAITHFUL(000b54e0, scratch_buffer_release);

}  // namespace d1::engine::cortex
