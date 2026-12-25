// The GPU's late latch (gfx/backend/camera_latch.h) on whatever Vulkan device there is (skipped without one): the turn
// comes from the mouse's totals at that time, within the scene's limits, once a frame; the rows become the constants, in
// both halves of the constant memory; with no turn nothing is written.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "backend/camera_latch.h"
#include "vk/vk.h"

namespace d1 {
void log(const char*, ...) {}
}  // namespace d1
using namespace d1;
using namespace d1::vk;

namespace {
int g_bad = 0;
void expect(bool ok, const char* what) {
    if (!ok) std::printf("FAILED: %s\n", what), ++g_bad;
}
bool near(float a, double b) { return std::fabs(double(a) - b) < 1e-5 * (1 + std::fabs(b)); }
}  // namespace

int main() {
    static vk::Context ctx;
    char error[512] = {};
    if (!vk::create_context(ctx, -1, nullptr, 0, error, sizeof error)) return std::printf("skipped: %s\n", error), 0;
    nb::GpuMemory memory;
    memory.init(ctx);
    constexpr uint64_t kSize = 160ull << 20;  // (more than the 128 MiB a storage buffer may be limited to)
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = kSize, bi.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VkBuffer buffer = VK_NULL_HANDLE;
    vkCreateBuffer(ctx.device, &bi, nullptr, &buffer);
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(ctx.device, buffer, &req);
    const VkDeviceMemory mem = memory.allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    void* mapped = nullptr;
    if (!mem || vkBindBufferMemory(ctx.device, buffer, mem, 0) || vkMapMemory(ctx.device, mem, 0, VK_WHOLE_SIZE, 0, &mapped))
        return std::printf("skipped: no memory\n"), 0;
    float* const constants = static_cast<float*>(mapped);

    static nb::CameraLatch latch;
    if (!latch.open(ctx, memory, buffer, uint64_t(constants), kSize)) return std::printf("FAILED: open\n"), 1;
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.queueFamilyIndex = ctx.queue_family;
    VkCommandPool pool;
    vkCreateCommandPool(ctx.device, &pi, nullptr, &pool);
    // The submission of these lists, after the GPU has done the ones before it.
    const auto submit = [&](const std::vector<uint32_t>& handles) {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool, ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, ai.commandBufferCount = 1;
        VkCommandBuffer cmd;
        vkAllocateCommandBuffers(ctx.device, &ai, &cmd);
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd, &begin);
        latch.record(cmd, handles);
        vkEndCommandBuffer(cmd);
        VkCommandBufferSubmitInfo ci{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        ci.commandBuffer = cmd;
        VkSubmitInfo2 si{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        si.commandBufferInfoCount = 1, si.pCommandBufferInfos = &ci;
        expect(vkQueueSubmit2(ctx.queue, 1, &si, VK_NULL_HANDLE) == VK_SUCCESS && vkDeviceWaitIdle(ctx.device) == VK_SUCCESS, "submit");
    };
    // n constants from `at` (in vec4) for a list, each with its own polynomial.
    const auto fill = [&](uint32_t slot, const void* list, size_t at, uint32_t n) {
        std::vector<const float*> to(n);
        for (uint32_t i = 0; i < n; ++i) to[i] = constants + (at + i) * 4;
        nb::LatchRow* const r = latch.rows(slot, list, n, to.data());
        if (!r) return false;
        for (uint32_t i = 0; i < n; ++i)
            for (int c = 0; c < 4; ++c) {
                const float base = float(i) + 0.25f * float(c);
                constants[(at + i) * 4 + size_t(c)] = r[i].c[0][c] = base;
                r[i].c[1][c] = 2, r[i].c[2][c] = -3, r[i].c[3][c] = 5, r[i].c[4][c] = 7, r[i].c[5][c] = float(c);
            }
        return true;
    };
    const auto turned = [&](size_t at, uint32_t n, double y, double p) {
        for (uint32_t i = 0; i < n; ++i)
            for (int c = 0; c < 4; ++c) {
                const double base = i + 0.25 * c;
                if (!near(constants[(at + i) * 4 + size_t(c)], base + 2 * y - 3 * p + 5 * y * y + 7 * p * p + c * y * p)) return false;
            }
        return constants[(at + n) * 4] == 0;  // (and nothing after them)
    };

    constexpr size_t kEarly = 1000, kLate = (150ull << 20) / 16;  // one place in each half
    int list_a, list_b;
    // counts across the wrap; the totals move between the camera and the GPU's look, and again between two submissions
    latch.mouse(INT32_MAX - 9, 100);
    uint32_t slot = latch.begin({{INT32_MAX - 9, 100}, {-0.001f, 0.002f}, {-0.1f, -0.1f}, {0.1f, 0.1f}});
    expect(fill(slot, &list_a, kEarly, 130) && fill(slot, &list_b, kLate, 3), "rows");
    latch.recorded(&list_a, 7), latch.recorded(&list_b, 8);
    expect(latch.due({7}) && !latch.due({9}), "due");
    latch.mouse(int32_t(uint32_t(INT32_MAX) - 9 + 40), 110);
    submit({7});
    latch.mouse(5000, 5000);
    submit({8});
    expect(turned(kEarly, 130, -0.04, 0.02), "the turn is what the mouse did");
    expect(turned(kLate, 3, -0.04, 0.02), "one turn a frame, and the second half of the memory");
    expect(!latch.due({7, 8}), "done with");
    // limits
    latch.mouse(1000000, -1000000);
    slot = latch.begin({{0, 0}, {0.001f, 0.001f}, {-0.05f, -0.02f}, {0.03f, 0.05f}});
    fill(slot, &list_a, kEarly, 4), constants[(kEarly + 4) * 4] = 0, latch.recorded(&list_a, 1), submit({1});
    expect(turned(kEarly, 4, 0.03, -0.02), "the limits");
    // no turn: not written, whatever the row says
    latch.mouse(3, 4);
    slot = latch.begin({{3, 4}, {0.001f, 0.001f}, {-1, -1}, {1, 1}});
    fill(slot, &list_a, kEarly, 1), constants[kEarly * 4] = 42, latch.recorded(&list_a, 2), submit({2});
    expect(constants[kEarly * 4] == 42, "no turn, no write");
    // lists that come to nothing, and addresses that aren't constants
    fill(slot, &list_a, kEarly, 1), latch.recorded(&list_a, UINT32_MAX);
    fill(slot, &list_b, kEarly, 1), latch.recorded(&list_b, 3), latch.dropped(3);
    expect(!latch.due({3}), "dropped");
    const float elsewhere[4] = {};
    const float* const to = elsewhere;
    expect(!latch.rows(slot, &list_a, 1, &to), "not the constant memory");
    std::printf("camera latch: %s on %s\n", g_bad ? "FAILED" : "ok", ctx.name);
    return g_bad != 0;
}
