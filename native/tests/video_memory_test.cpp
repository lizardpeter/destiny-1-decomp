// Video memory's limit and how the CPU reaches it (gfx/backend/video_memory.h).
#include "backend/video_memory.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

using namespace d1::nb;
namespace d1 { void log(const char*, ...) {} }
namespace d1::vk { PFN_vkGetPhysicalDeviceMemoryProperties2 vkGetPhysicalDeviceMemoryProperties2; }
#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

static uint64_t g_budget, g_usage;
static VKAPI_ATTR void VKAPI_CALL properties(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties2* p) {
    auto* b = static_cast<VkPhysicalDeviceMemoryBudgetPropertiesEXT*>(p->pNext);
    b->heapBudget[0] = g_budget, b->heapUsage[0] = g_usage;
}
static VkPhysicalDeviceMemoryProperties card(uint64_t video, uint64_t window) {
    constexpr VkMemoryPropertyFlags dl = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, hv = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkPhysicalDeviceMemoryProperties m{};
    m.memoryHeapCount = 3, m.memoryTypeCount = window ? 3 : 2;
    m.memoryHeaps[0] = {video, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT}, m.memoryHeaps[1] = {32ull << 30, 0}, m.memoryHeaps[2] = {window, VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
    m.memoryTypes[0] = {dl, 0}, m.memoryTypes[1] = {hv, 1}, m.memoryTypes[2] = {dl | hv, window == video ? 0u : 2u};
    return m;
}

int main() {
    constexpr uint64_t G = 1ull << 30, M = 1ull << 20;
    CHECK(reach_of(card(8 * G, 256 * M), false) == Reach::Window);  // ReBAR off
    CHECK(reach_of(card(8 * G, 8 * G), false) == Reach::Whole);     // on
    CHECK(reach_of(card(8 * G, 0), false) == Reach::Hidden);
    CHECK(reach_of(card(8 * G, 8 * G), true) == Reach::Shared);

    CHECK(RoomLevels::of(0, 0) == Room::Plenty && RoomLevels::of(79 * M, 100 * M) == Room::Plenty && RoomLevels::of(80 * M, 100 * M) == Room::Tight);
    CHECK(RoomLevels::of(90 * M, 100 * M) == Room::Over && RoomLevels::of(97 * M, 100 * M) == Room::Full && RoomLevels::of(200 * M, 100 * M) == Room::Full);
    CHECK(RoomLevels::excess(89 * M, 100 * M) == 0 && RoomLevels::excess(95 * M, 100 * M) == 9 * M && RoomLevels::excess(300 * M, 100 * M) == 214 * M);
    CHECK(RoomLevels::of(95 * M - RoomLevels::excess(95 * M, 100 * M), 100 * M) == Room::Tight);  // (one trim is enough)

    // the driver's figures, less what the renderer holds with nothing in it
    d1::vk::vkGetPhysicalDeviceMemoryProperties2 = properties;
    d1::vk::Context ctx;
    ctx.memory = card(8 * G, 8 * G), ctx.memory_budget = true, ctx.props.deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    g_budget = 6 * G, g_usage = 1 * G;
    VideoMemory v;
    v.init(ctx);
    CHECK(v.direct() && v.limit() == 6 * G && v.used() == 1 * G && v.room() == Room::Plenty && !v.excess());
    g_budget = 4 * G, g_usage = 4 * G;  // (another program took some)
    v.update(2 * G, 256 * M);
    CHECK(v.used() == 4 * G - 256 * M && v.room() == Room::Over && v.excess() > 0);
    // a driver that doesn't say: what the renderer holds, against four fifths of the heap
    ctx.memory_budget = false;
    v.update(7 * G, 0);
    CHECK(v.used() == 7 * G && v.limit() == 8 * G / 5 * 4 && v.room() == Room::Full);
    std::puts("video memory passed");
}
