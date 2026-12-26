// Index heap (named by the checks in 000b10f0). Its links are offsets from the arena.
// 000b0f60 fills the header and updates the adjacent blocks. Proposed path and names.
// Verified by tests/replay/verify_memory_blocks.py.
#include <cstddef>
#include <cstring>

#include "d1/image.h"

namespace d1::engine {
namespace {
struct IndexHeap {
    uint8_t unknown[0x30];
    const uint8_t* base;
    uint8_t unknown_38[0x18];
    uint64_t size;
    uint8_t unknown_58[0x28];
    uint64_t head, tail, cursor;
    uint8_t unknown_98[0x20];
    uint64_t reserved;
    uint8_t unknown_c0[4];
    uint8_t wide_header;
};
struct IndexBlock {
    uint32_t size_flags;
    uint8_t unknown_04[12];
    uint64_t next, previous;
};
static_assert(offsetof(IndexHeap, base) == 0x30 && offsetof(IndexHeap, size) == 0x50);
static_assert(offsetof(IndexHeap, head) == 0x80 && offsetof(IndexHeap, tail) == 0x88);
static_assert(offsetof(IndexHeap, cursor) == 0x90 && offsetof(IndexHeap, reserved) == 0xb8);
static_assert(offsetof(IndexHeap, wide_header) == 0xc4);
static_assert(offsetof(IndexBlock, size_flags) == 0 && offsetof(IndexBlock, previous) == 0x18);
static_assert(sizeof(IndexBlock) == 0x20);

uint64_t header(const IndexHeap* heap) { return heap->wide_header ? 0x40 : 0x20; }

uint32_t block_bytes(const IndexHeap* heap, uint64_t payload) {
    uint32_t packed;
    std::memcpy(&packed, heap->base + (payload - header(heap)) + offsetof(IndexBlock, size_flags), sizeof(packed));
    return packed & 0x0fffffff;
}
}  // namespace

D1_GAME_ABI uint64_t index_heap_header_bytes(const IndexHeap* heap) { return header(heap); }
D1_FAITHFUL(000b0f40, index_heap_header_bytes);

D1_GAME_ABI uint64_t index_heap_capacity(const IndexHeap* heap) { return heap->size - heap->reserved; }
D1_FAITHFUL(000b12e0, index_heap_capacity);

D1_GAME_ABI uint64_t index_heap_payload_bytes(const IndexHeap* heap, uint64_t payload) {
    return block_bytes(heap, payload) - header(heap);
}
D1_FAITHFUL(000b1b00, index_heap_payload_bytes);

D1_GAME_ABI uint32_t index_heap_block_bytes(const IndexHeap* heap, uint64_t payload) {
    return block_bytes(heap, payload);
}
D1_FAITHFUL(000b1b30, index_heap_block_bytes);

D1_GAME_ABI uint64_t index_heap_offset(const IndexHeap* heap, const void* address) {
    return uintptr_t(address) - uintptr_t(heap->base);
}
D1_FAITHFUL(000b1fd0, index_heap_offset);

D1_GAME_ABI uint64_t index_heap_payload_offset(const IndexHeap* heap, uint64_t block) {
    return block + header(heap);
}
D1_FAITHFUL(000b1fe0, index_heap_payload_offset);

D1_GAME_ABI uint64_t index_heap_block_offset(const IndexHeap* heap, uint64_t payload) {
    return payload - header(heap);
}
D1_FAITHFUL(000b2000, index_heap_block_offset);

D1_GAME_ABI uint64_t index_heap_head(const IndexHeap* heap) { return heap->head; }
D1_FAITHFUL(000b2020, index_heap_head);

D1_GAME_ABI uint64_t index_heap_tail(const IndexHeap* heap) { return heap->tail; }
D1_FAITHFUL(000b2030, index_heap_tail);

D1_GAME_ABI uint64_t index_heap_cursor(const IndexHeap* heap) { return heap->cursor; }
D1_FAITHFUL(000b2040, index_heap_cursor);

D1_GAME_ABI uint64_t index_heap_previous(const IndexHeap* heap, uint64_t block) {
    uint64_t previous;
    std::memcpy(&previous, heap->base + block + offsetof(IndexBlock, previous), sizeof(previous));
    return previous;
}
D1_FAITHFUL(000b2060, index_heap_previous);

}  // namespace d1::engine
