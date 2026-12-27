// The native backend's GPU memory: device memory for buffers (each its own allocation) and images
// (256 MiB blocks per memory type, best fit with a free list per block: drivers limit the number of
// allocations, Windows drivers often to 4096; large or dedicated-preferring images get their own).
#pragma once
#include <cstdint>
#include <map>
#include <vector>

#include "vk/vk.h"
#include "video_memory.h"

namespace d1::nb {

// A suballocation (block -1: an allocation of its own).
struct Alloc {
    VkDeviceMemory mem = VK_NULL_HANDLE;
    uint64_t offset = 0, size = 0;
    int block = -1;
};

class GpuMemory {
public:
    void init(const vk::Context& ctx) { ctx_ = &ctx; }
    // An allocation of its own: the first memory type with the required properties, the preferred
    // ones tried first (type: the one taken). next: a pNext chain (dedicated allocation info).
    VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred,
                            const void* next = nullptr, uint32_t* type = nullptr);
    // The type to import the process's own memory as (of bits: what the driver takes for the pointer), or UINT32_MAX:
    // host-coherent, and host-cached where one is offered. The CPU caches those pages; an integrated GPU told that they
    // are not cached may read them past the CPU's cache, and get what was there before the last writes. Logs the choice.
    uint32_t import_type(uint32_t bits) const;
    // Device-local memory for an image (not thread-safe: the caller's lock).
    Alloc image_memory(VkMemoryRequirements req, VkImage image, bool requires_dedicated, bool prefers_dedicated);
    void free(Alloc& a);

    // Its share of the video memory asked for again (video); past the limit, blocks with nothing in them go back.
    void poll();
    VideoMemory video;

    uint64_t used() const { return used_; }
    uint64_t reserved() const { return reserved_; }
    size_t blocks() const { return blocks_.size(); }
    uint64_t scans = 0, blocks_made = 0;  // (statistics; the caller resets them)

private:
    struct Block {
        VkDeviceMemory mem = VK_NULL_HANDLE;
        uint32_t type = 0;
        uint64_t size = 0;
        std::map<uint64_t, uint64_t> free;           // offset -> size
        std::multimap<uint64_t, uint64_t> by_size;  // size -> offset (the same ranges, for best fit)
        void add(uint64_t off, uint64_t size);
        void remove(uint64_t off, uint64_t size);
    };
    const vk::Context* ctx_ = nullptr;
    std::vector<Block> blocks_;
    uint64_t used_ = 0, reserved_ = 0, dedicated_ = 0;  // (used: images; reserved: the blocks; dedicated: the rest)
};

}  // namespace d1::nb
