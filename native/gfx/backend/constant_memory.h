#pragma once
// The game's constant memory: one buffer of the graphics driver's own memory, mapped for good. The engine writes a draw's
// constants straight into it (bones, matrices, colours) and the draw names the range: no copy, and nothing of the
// process's own is lent to the GPU. On a card of its own that is video memory the CPU can write, if there is any left;
// else memory both see. The CPU only writes it, in order: reading may be very slow (it need not be cached; P0225).
// What a thread wrote is out when it ends its recording: the lock taken there empties its write buffers.
#include <cstdint>

#include "gpu_memory.h"

namespace d1 { void log(const char* fmt, ...); }
namespace d1::nb {

class ConstantMemory {
public:
    // The memory, or null (logged).
    uint8_t* open(const vk::Context& ctx, GpuMemory& memory, uint64_t size) {
        using namespace vk;
        const auto refuse = [](const char* what) { return log("native renderer: BLOCKER: no memory for the game's constants: %s", what), nullptr; };
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = size, ci.usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;  // (storage: the late latch)
        if (vkCreateBuffer(ctx.device, &ci, nullptr, &buffer_) != VK_SUCCESS) return refuse("the buffer");
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(ctx.device, buffer_, &req);
        uint32_t type = 0;
        const VkDeviceMemory mem = memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                                   VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, nullptr, &type);
        if (!mem || vkBindBufferMemory(ctx.device, buffer_, mem, 0) != VK_SUCCESS) return refuse("the driver has none the CPU can write");
        void* at = nullptr;
        if (vkMapMemory(ctx.device, mem, 0, VK_WHOLE_SIZE, 0, &at) != VK_SUCCESS) return refuse("it can't be mapped");
        base_ = uint64_t(at), size_ = size;
        const VkMemoryPropertyFlags f = ctx.memory.memoryTypes[type].propertyFlags;
        log("native renderer: game constant memory: %llu MiB of the driver's at %p, type %u (%s, %s)", (unsigned long long)(size >> 20), at, type,
            f & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT ? "device-local" : "host", f & VK_MEMORY_PROPERTY_HOST_CACHED_BIT ? "cached" : "write-combined");
        return static_cast<uint8_t*>(at);
    }
    VkBuffer buffer() const { return buffer_; }
    uint64_t base() const { return base_; }
    uint64_t size() const { return size_; }
    // Where `bytes` at an address are in the buffer; UINT64_MAX: not all in it.
    uint64_t offset(uint64_t address, uint64_t bytes) const {
        const uint64_t at = address - base_;
        return address >= base_ && at <= size_ && bytes <= size_ - at ? at : UINT64_MAX;
    }

private:
    VkBuffer buffer_ = VK_NULL_HANDLE;
    uint64_t base_ = 0, size_ = 0;
};

}  // namespace d1::nb
