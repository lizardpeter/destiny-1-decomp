// How much video memory there is (video_memory.h).
#include "video_memory.h"

#include <algorithm>
#include <cstdlib>

namespace d1 { void log(const char* fmt, ...); }
namespace d1::nb {
using namespace d1::vk;

// The heap most device-local memory is in.
static uint32_t video_heap(const VkPhysicalDeviceMemoryProperties& m) {
    uint32_t best = 0;
    uint64_t size = 0;
    for (uint32_t i = 0; i < m.memoryHeapCount; ++i)
        if ((m.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && m.memoryHeaps[i].size > size) best = i, size = m.memoryHeaps[i].size;
    return best;
}

Reach reach_of(const VkPhysicalDeviceMemoryProperties& m, bool integrated) {
    constexpr VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    uint64_t most = 0;
    for (uint32_t i = 0; i < m.memoryTypeCount; ++i)
        if ((m.memoryTypes[i].propertyFlags & want) == want) most = std::max<uint64_t>(most, m.memoryHeaps[m.memoryTypes[i].heapIndex].size);
    if (!most) return Reach::Hidden;
    if (integrated) return Reach::Shared;
    // (the window is a heap of its own of 256 MiB, less what the driver keeps; whole, the types share the video heap)
    return most >= m.memoryHeaps[video_heap(m)].size / 2 ? Reach::Whole : Reach::Window;
}
const char* reach_name(Reach r) {
    return r == Reach::Whole ? "all of it (Resizable BAR on)" : r == Reach::Window ? "a small window of it (Resizable BAR off)"
         : r == Reach::Shared ? "all of it (shared with the PC)" : "none of it";
}

void VideoMemory::init(const Context& ctx) {
    ctx_ = &ctx;
    heap_ = video_heap(ctx.memory);
    if (const char* v = std::getenv("D1_NG_VRAM_MB")) test_limit_ = uint64_t(std::max(0ll, std::atoll(v))) << 20;
    reach_ = reach_of(ctx.memory, ctx.props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU);
    update(0, 0);
    log("native renderer: video memory %.0f MiB, this game may use %.0f MiB of it now (%s); the CPU can write %s",
        double(ctx.memory.memoryHeaps[heap_].size) / 1048576.0, double(limit_) / 1048576.0,
        test_limit_ ? "D1_NG_VRAM_MB" : ctx.memory_budget ? "the system's figure" : "a guess: the driver doesn't say", reach_name(reach_));
}

void VideoMemory::update(uint64_t held, uint64_t idle) {
    const uint64_t size = ctx_->memory.memoryHeaps[heap_].size;
    uint64_t limit = size / 5 * 4, used = 0;
    if (ctx_->memory_budget) {
        VkPhysicalDeviceMemoryBudgetPropertiesEXT b{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT};
        VkPhysicalDeviceMemoryProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, &b};
        vkGetPhysicalDeviceMemoryProperties2(ctx_->gpu, &p);
        if (b.heapBudget[heap_]) limit = b.heapBudget[heap_];
        used = b.heapUsage[heap_];
    }
    used = std::max(used, held);
    if (test_limit_) limit = std::min(limit, test_limit_);
    used -= std::min(used, idle);
    used_ = used, limit_ = limit;
    room_.store(RoomLevels::of(used, limit), std::memory_order_relaxed);
}

}  // namespace d1::nb
