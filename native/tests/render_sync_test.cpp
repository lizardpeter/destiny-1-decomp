// The GPU's waits (gfx/backend/render_sync.h): which barriers a command buffer's passes, copies and the engine's
// sync calls record, against a stand-in for the driver.
#include "backend/render_sync.h"

#include <cstdio>
#include <cstdlib>
#include <set>

using namespace d1::nb;
namespace d1::vk { PFN_vkCmdPipelineBarrier2 vkCmdPipelineBarrier2; }

#define CHECK(x) do { if (!(x)) { std::printf("line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)

struct Seen {
    int calls = 0, everything = 0, memory = 0;
    std::multiset<VkImage> ordered, readable;
} seen;
static VKAPI_ATTR void VKAPI_CALL record(VkCommandBuffer, const VkDependencyInfo* d) {
    ++seen.calls;
    for (uint32_t i = 0; i < d->memoryBarrierCount; ++i)
        ++(d->pMemoryBarriers[i].srcStageMask == VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT ? seen.everything : seen.memory);
    for (uint32_t i = 0; i < d->imageMemoryBarrierCount; ++i) {
        const auto& b = d->pImageMemoryBarriers[i];
        CHECK(b.oldLayout == VK_IMAGE_LAYOUT_GENERAL && b.newLayout == VK_IMAGE_LAYOUT_GENERAL && b.srcAccessMask);
        (b.dstAccessMask & VK_ACCESS_2_SHADER_SAMPLED_READ_BIT ? seen.readable : seen.ordered).insert(b.image);
    }
}
static Seen since() { const Seen s = seen; seen = {}; return s; }

int main() {
    d1::vk::vkCmdPipelineBarrier2 = record;
    const VkCommandBuffer cmd = VK_NULL_HANDLE;
    Image a, b, z;
    a.image = VkImage(uintptr_t(1)), b.image = VkImage(uintptr_t(2)), z.image = VkImage(uintptr_t(3)), z.depth = true;
    const Image* const pa[9] = {&a, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &z};
    const Image* const pb[9] = {&b};
    using Ask = RenderSync::Ask;
    RenderSync s;
    s.barrier(cmd);
    CHECK(since().everything == 1);
    CHECK(s.wait_all() == Ask::nothing);  // (nothing since)

    // the engine flushes a target while it is attached: readable at the pass's end, the depth target not
    s.begin_pass(pa, 0), s.drew();
    CHECK(s.flush(&a) == Ask::at_pass_end && s.flush(&a) == Ask::at_pass_end && s.flush(&b) == Ask::nothing);
    CHECK(since().calls == 0);
    CHECK(s.end_pass(cmd));
    Seen x = since();
    CHECK(x.readable.size() == 1 && x.readable.count(a.image) && x.ordered.empty() && !x.everything);
    CHECK(s.flush(&a) == Ask::nothing && !s.end_pass(cmd));

    // the next pass attaches the depth target again: ordered, once; a pass sharing nothing is not
    CHECK(s.order(cmd, pb, 9) == 0 && since().calls == 0);
    CHECK(s.order(cmd, pa, 9) == 1);
    x = since();
    CHECK(x.ordered.count(z.image) == 1 && x.ordered.size() == 1);
    CHECK(s.order(cmd, pa, 9) == 0);

    // a flush of a target an earlier pass rendered, inside another pass: needs the pass ended
    s.begin_pass(pb, 0), s.drew();
    CHECK(s.flush(&z) == Ask::now);
    CHECK(!s.end_pass(cmd) && since().calls == 0);
    const Image* const depth[1] = {&z};
    s.make_readable(cmd, depth, 1);
    CHECK(since().readable.count(z.image) == 1 && s.flush(&z) == Ask::nothing);

    // the engine's wait: b is still owed; inside a pass that attaches it, its end does it
    s.begin_pass(pb, 0), s.drew();
    CHECK(s.wait_all() == Ask::at_pass_end && s.end_pass(cmd));
    x = since();
    CHECK(x.memory == 1 && x.readable.empty() && s.flush(&b) == Ask::nothing && s.order(cmd, pb, 9) == 0);

    // but not with a target of an earlier pass owed, nor after other work
    s.begin_pass(pa, 0), s.drew(), s.end_pass(cmd);
    s.begin_pass(pb, 0), s.drew();
    CHECK(s.wait_all() == Ask::now);
    s.end_pass(cmd), s.barrier(cmd), since();
    CHECK(s.wait_all() == Ask::nothing && s.order(cmd, pa, 9) == 0);
    s.worked_outside();
    s.begin_pass(pb, 0);
    CHECK(s.wait_all() == Ask::now);
    s.end_pass(cmd), s.barrier(cmd), since();

    // an attachment its draws only sample stays readable; it is still ordered before the next that writes it
    s.begin_pass(pa, 1u << 8), s.drew();
    CHECK(s.flush(&z) == Ask::nothing && s.flush(&a) == Ask::at_pass_end);
    s.end_pass(cmd);
    CHECK(s.order(cmd, depth, 1) == 1);

    // more images than one call records
    Image many[20];
    const Image* p[20];
    RenderSync t;
    t.barrier(cmd);
    for (int i = 0; i < 20; ++i) many[i].image = VkImage(uintptr_t(100 + i)), p[i] = &many[i];
    for (int i = 0; i < 18; i += 9) t.begin_pass(p + i, 0), t.end_pass(cmd);
    since();
    CHECK(t.order(cmd, p, 20) == 18 && since().ordered.size() == 18);
    std::puts("render sync passed");
}
