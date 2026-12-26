// The engine's memory manager ("cortex") set up at the start (000b3820), its two heaps of blocks (000b4b30, 000b4c40), and
// what tidies it between levels (000b41b0). Names made up (records/names.tsv).
#pragma once
#include <cstddef>
#include <cstdint>

#include "d1/image.h"

namespace d1::engine {

struct MemorySizes {
    uint8_t fixed;  // the pools' sizes are given (01af9cc8..01af9ce0) and not made from the numbers below
    uint8_t pad_01[7];
    uint64_t sizes[15];  // +0x08
};
static_assert(sizeof(MemorySizes) == 0x80);
// Those of sizes[] that this code reads. Pool 0 has room for the two heaps too, and pools 0 and 2 for what 000d3310 says.
enum : int { kPool2A = 2, kPool0 = 3, kPool1 = 4, kPool2B = 5, kPool3 = 6, kMainHeap = 8, kScratchHeap = 9 };
constexpr uint64_t kMemorySizes = 0x01af9ce8;
constexpr uint64_t kFixedPool0Room = 0x01af9cc8, kFixedPool0 = 0x01af9cd0, kFixedPool1Room = 0x01af9cd8, kFixedPool2Room = 0x01af9ce0;
constexpr uint64_t kPools = 0x01af9d68;      // five of 0x70 bytes
constexpr uint64_t kBlockTable = 0x01ad5000;
constexpr uint64_t kLastBlocks = 0x01af9cc0;
constexpr uint64_t kMemoryMutex = 0x01afa148;  // (clock.h's kGlobalMutex)
constexpr uint64_t kMemoryReady = 0x01afa151;

struct BlockHeap {
    uint8_t made;  // +0x00
    uint8_t pad_01[7];
    uint8_t heap[0x10];  // +0x08: its memory and size (000b4f30)
    uint64_t peak;       // +0x18: maximum reported by heap_handle_used
    uint64_t used[53];   // +0x20: usable bytes by allocation ID (01009cb0)
    uint64_t mutex;  // +0x1c8
};
static_assert(offsetof(BlockHeap, peak) == 0x18 && offsetof(BlockHeap, used) == 0x20);
static_assert(sizeof(BlockHeap) == 0x1d0 && offsetof(BlockHeap, mutex) == 0x1c8);
constexpr uint64_t kMainBlockHeap = 0x01afa180, kScratchBlockHeap = 0x01afa350;

// Functions told before (1) and after (2) the pools are tidied.
struct TidyListeners {
    int32_t count;
    uint32_t pad_04;
    using Listener = D1_GAME_ABI void (*)(int32_t);
    Listener told[1];
};
constexpr uint64_t kTidyListeners = 0x01afa158;

D1_GAME_ABI void memory_start(const MemorySizes* sizes);  // 000b3820: once; null for the default sizes
D1_GAME_ABI void main_heap_make(uint64_t bytes);          // 000b4b30
D1_GAME_ABI void scratch_heap_make(uint64_t bytes);       // 000b4c40
D1_GAME_ABI uint8_t memory_tidy();                        // 000b41b0

// What the console's version and the PC's share: `make` makes a mutex in a slot, called "cortex".
template <class Make>
void memory_start_with(const MemorySizes* sizes, Make make) {
    if (image_global<uint8_t>(kMemoryReady)) return;
    static constexpr uint64_t kDefaults[15] = {0xaf00000, 0, 0x20000000, 0xdc00000, 0xf00000, 0, 0xf00000, 0xd00000, 0x200000, 0x200000,
                                               0xf300000, 0x800000, 0x7b600000, 0x90000000, 0x2800000};
    MemorySizes& s = image_global<MemorySizes>(kMemorySizes);
    s.fixed = sizes ? sizes->fixed : 1;
    for (int i = 0; i < 15; ++i) s.sizes[i] = sizes ? sizes->sizes[i] : kDefaults[i];
    const auto size = [&](int i) { return s.sizes[i]; };
    game_function<D1_GAME_ABI uint8_t()>(0x000014d0)();
    const auto units = [](uint64_t bytes) { return (bytes + 0xffff) & ~uint64_t(0xffff); };
    uint64_t pool0, pool0_room, pool1, pool1_room, pool2, pool2_room;
    if (!s.fixed) {
        uint64_t more0 = 0, more2 = 0;
        game_function<D1_GAME_ABI void(MemorySizes*, uint64_t*, uint64_t*)>(0x000d3310)(&s, &more0, &more2);
        pool2_room = pool2 = units(more2 + size(kPool2A) + size(kPool2B));
        pool0_room = pool0 = units(more0 + size(kPool0) + size(kMainHeap) + size(kScratchHeap));
        pool1_room = pool1 = size(kPool1);
    } else {
        pool2 = 0x100000, pool2_room = image_global<uint64_t>(kFixedPool2Room);
        pool1 = 0, pool1_room = image_global<uint64_t>(kFixedPool1Room);
        pool0 = image_global<uint64_t>(kFixedPool0), pool0_room = image_global<uint64_t>(kFixedPool0Room);
    }
    const uint64_t pool3 = size(kPool3);
    game_function<D1_GAME_ABI void*(void*, int32_t, uint64_t)>(0x012aa980)(&image_global<uint8_t>(kPools), 0, 5 * 0x70);  // memset
    const auto pool = game_function<D1_GAME_ABI void(int32_t, uint32_t, uint64_t, uint64_t, uint32_t)>(0x000b3c30);
    pool(0, 0, pool0, pool0_room, 0);
    pool(1, 0, pool1, pool1_room, 1);
    if (s.fixed) s.sizes[kPool2B] = 0;
    pool(2, 1, pool2, pool2_room, 0);
    pool(3, 0, pool3, pool3, 0);
    pool(4, 0, 0, 0, 0);
    if (const uint64_t bytes = size(kMainHeap)) game_function<D1_GAME_ABI void(uint64_t)>(0x000b4b30)(bytes);
    if (const uint64_t bytes = size(kScratchHeap)) game_function<D1_GAME_ABI void(uint64_t)>(0x000b4c40)(bytes);
    uint8_t* const table = &image_global<uint8_t>(kBlockTable);
    game_function<D1_GAME_ABI void(void*, uint64_t, uint32_t, uint32_t, void*, void*)>(0x00076d30)(table, 0x140, 0x1d1, 0x91, table + 0x30,
                                                                                                   table + 0x24570);
    image_global<uint16_t>(kLastBlocks) = 0xffff, image_global<uint16_t>(kLastBlocks + 2) = 0xffff;
    image_global<uint32_t>(kLastBlocks + 4) = 0;
    game_function<D1_GAME_ABI void()>(0x000b4600)();
    make(&image_global<uint64_t>(kMemoryMutex));
    image_global<uint8_t>(kMemoryReady) = 1;
}
template <class Make>
void block_heap_make_with(BlockHeap& h, uint64_t bytes, uint64_t name, Make make) {
    h.made = 1;
    game_function<D1_GAME_ABI void(void*, uint64_t, const char*)>(0x000b4f30)(h.heap, bytes, &image_global<const char>(name));
    const auto exists = game_function<D1_GAME_ABI bool(void*)>(0x000b4f80);
    h.peak = exists(h.heap) ? game_function<D1_GAME_ABI uint64_t(void*)>(0x000b4f90)(h.heap) : 0;
    h.used[0] = 0;  // 000b4b7c and 000b4c8c clear just the first counter.
    make(&h.mutex);
    exists(h.heap);
}
template <class Lock, class Unlock>
void memory_tidy_with(Lock lock, Unlock unlock) {
    const TidyListeners& l = image_global<TidyListeners>(kTidyListeners);
    for (int32_t i = 0; i < l.count; ++i) l.told[i](1);
    lock();
    const auto tidy = game_function<D1_GAME_ABI uint64_t(int32_t)>(0x000b4030);
    tidy(4), tidy(1);
    unlock();
    for (int32_t i = 0; i < l.count; ++i) l.told[i](2);
}

}  // namespace d1::engine
