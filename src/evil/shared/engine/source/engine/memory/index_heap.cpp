// Index heap (named by the checks in 000b10f0). Its links are offsets from the arena.
// 000b0f60 fills the header and updates the adjacent blocks. Proposed path and names.
// Verified by tests/replay/verify_memory_blocks.py.
#include <cstring>

#include "index_heap.h"

namespace d1::engine::cortex {
namespace {
uint32_t block_bytes(const IndexHeap* heap, uint64_t payload) {
    uint32_t packed;
    std::memcpy(&packed, heap->block.base + (payload - heap->header()) + offsetof(IndexBlock, size_flags), sizeof(packed));
    return packed & 0x0fffffff;
}
}  // namespace

D1_GAME_ABI uint64_t index_heap_header_bytes(const IndexHeap* heap) { return heap->header(); }
D1_FAITHFUL(000b0f40, index_heap_header_bytes);

D1_GAME_ABI uint64_t index_heap_capacity(const IndexHeap* heap) { return heap->block.bytes - heap->reserved; }
D1_FAITHFUL(000b12e0, index_heap_capacity);

D1_GAME_ABI uint64_t index_heap_payload_bytes(const IndexHeap* heap, uint64_t payload) {
    return block_bytes(heap, payload) - heap->header();
}
D1_FAITHFUL(000b1b00, index_heap_payload_bytes);

D1_GAME_ABI uint32_t index_heap_block_bytes(const IndexHeap* heap, uint64_t payload) {
    return block_bytes(heap, payload);
}
D1_FAITHFUL(000b1b30, index_heap_block_bytes);

D1_GAME_ABI uint64_t index_heap_offset(const IndexHeap* heap, const void* address) {
    return uintptr_t(address) - uintptr_t(heap->block.base);
}
D1_FAITHFUL(000b1fd0, index_heap_offset);

D1_GAME_ABI uint64_t index_heap_payload_offset(const IndexHeap* heap, uint64_t block) {
    return block + heap->header();
}
D1_FAITHFUL(000b1fe0, index_heap_payload_offset);

D1_GAME_ABI uint64_t index_heap_block_offset(const IndexHeap* heap, uint64_t payload) {
    return payload - heap->header();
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
    std::memcpy(&previous, heap->block.base + block + offsetof(IndexBlock, previous), sizeof(previous));
    return previous;
}
D1_FAITHFUL(000b2060, index_heap_previous);

}  // namespace d1::engine::cortex
