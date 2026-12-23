// The memory console command buffers are written in, and the labels their lists end with: the ordering system at
// 026e4840 hands each command list 0x80000-byte blocks of a pool and takes them back when the GPU has reached the
// list's label. Names made up (records/names.tsv); fields not yet understood are padding.
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"
#include "engine/gfx/device_context.h"

namespace d1::engine::gfx {

// A list's label: the value the GPU writes when it has finished the list (0: free; a list still open has 0x80000
// added), and the first of the list's blocks (-1: none; 0xcdcdcdcd: freed).
struct ListLabel {
    int32_t value;   // +0x00
    int32_t block;   // +0x04
};

struct OrderingSystem {
    ListLabel* labels;          // +0x00 0x200 of them, used in turn
    uint32_t oldest, next;      // +0x08 the labels in use are [oldest, next)
    uint8_t unknown_10[4];
    int32_t waits_to_report;    // +0x14 counted down by each wait, to 0
    uint8_t unknown_18[8];
    volatile int32_t* reached;  // +0x20 the last label the GPU wrote
    uint8_t* shared;            // +0x28 the system itself, for the calls that read and swap `oldest`
    void* pool;                 // +0x30 the blocks (0006b150)
};
static_assert(offsetof(OrderingSystem, waits_to_report) == 0x14 && offsetof(OrderingSystem, reached) == 0x20 && offsetof(OrderingSystem, pool) == 0x30);

constexpr uint32_t kCommandBlockBytes = 0x80000;

// 007ef7d0: the ordering system with a pool of `bytes` of command memory.
D1_GAME_ABI void ordering_init(OrderingSystem* o, uint32_t bytes);
// 007ef9c0: two blocks for a list that begins, the draw and the constant command buffer's.
D1_GAME_ABI void ordering_list_memory(OrderingSystem* o, GfxContext** context);
// 007ef3a0: the list ends: its label takes the list's blocks, and (flush 1) the GPU writes the label there.
D1_GAME_ABI void ordering_end_label(OrderingSystem* o, uint32_t flush, uint32_t slot, CmdListRecord* record, GfxContext* context);
// 007ef180: waits until the GPU has reached the oldest label, then frees it and gives its list's blocks back.
D1_GAME_ABI void ordering_retire_oldest(OrderingSystem* o);
constexpr int32_t kLabelFreed = int32_t(0xcdcdcdcd);  // its `block`
constexpr uint32_t kOrderingLabels = 0x200;
// 007e5d50: one of the six worker devices.
D1_GAME_ABI bool worker_device_init(GfxDevice* device, GfxGlobals* globals);

}  // namespace d1::engine::gfx
