// When the GPU must wait (render_sync.h).
#include "render_sync.h"

#include <algorithm>

namespace d1::nb {
using namespace d1::vk;
namespace {
constexpr VkPipelineStageFlags2 kAttachmentStages = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
                                                    VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr VkAccessFlags2 kAttachmentWrites = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
constexpr VkAccessFlags2 kAttachmentReads = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
constexpr VkPipelineStageFlags2 kShaderStages = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
constexpr VkAccessFlags2 kShaderReads = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_SHADER_STORAGE_READ_BIT;

template <class T> bool has(const std::vector<T>& v, T x) { return std::find(v.begin(), v.end(), x) != v.end(); }
template <class T> void add(std::vector<T>& v, T x) { if (!has(v, x)) v.push_back(x); }
template <class T> bool take(std::vector<T>& v, T x) {
    const auto it = std::find(v.begin(), v.end(), x);
    if (it == v.end()) return false;
    v.erase(it);
    return true;
}

// Attachment writes, before later passes and copies and, to_shaders, shader reads.
template <class Barrier> void after_attachments(Barrier& b, bool to_shaders) {
    b.srcStageMask = kAttachmentStages, b.srcAccessMask = kAttachmentWrites;
    b.dstStageMask = kAttachmentStages | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT | (to_shaders ? kShaderStages : 0);
    b.dstAccessMask = kAttachmentReads | kAttachmentWrites | VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT |
                      (to_shaders ? kShaderReads : 0);
}
void record_memory(VkCommandBuffer cmd, const VkMemoryBarrier2& b) {
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &di);
}
}  // namespace

bool RenderSync::attached(const Image* x) const {
    return in_pass_ && std::find(attachments_, attachments_ + kAttachments, x) != attachments_ + kAttachments;
}

void RenderSync::record(VkCommandBuffer cmd, const Image* const* images, uint32_t count, bool to_shaders) {
    VkImageMemoryBarrier2 b[16];
    for (uint32_t at = 0; at < count;) {
        const uint32_t n = std::min(count - at, 16u);
        for (uint32_t i = 0; i < n; ++i) {
            const Image& x = *images[at + i];
            b[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            after_attachments(b[i], to_shaders);
            b[i].oldLayout = b[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
            b[i].srcQueueFamilyIndex = b[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b[i].image = x.image;
            b[i].subresourceRange = {VkImageAspectFlags(!x.depth ? VK_IMAGE_ASPECT_COLOR_BIT
                                                        : x.stencil ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT),
                                     0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
        }
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = n, di.pImageMemoryBarriers = b;
        vkCmdPipelineBarrier2(cmd, &di);
        at += n;
    }
}

void RenderSync::barrier(VkCommandBuffer cmd) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    record_memory(cmd, b);
    idle_ = true, in_pass_ = outside_ = all_due_ = false;
    rendered_.clear(), due_.clear(), unordered_.clear();
}

void RenderSync::begin_pass(const Image* const* attachments, uint32_t read_only) {
    std::copy(attachments, attachments + kAttachments, attachments_);
    in_pass_ = true;
    for (int i = 0; i < kAttachments; ++i)
        if (attachments[i] && !(read_only >> i & 1)) add(rendered_, attachments[i]);
}

bool RenderSync::end_pass(VkCommandBuffer cmd) {
    if (!in_pass_) return false;
    in_pass_ = false;
    for (const Image* x : attachments_)
        if (x) add(unordered_, x);
    if (all_due_) {  // (only this command buffer's attachment writes are owed: wait_all)
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        after_attachments(b, true);
        record_memory(cmd, b);
        all_due_ = false;
        rendered_.clear(), due_.clear(), unordered_.clear();
        return true;
    }
    if (due_.empty()) return false;
    make_readable(cmd, due_.data(), uint32_t(due_.size()));
    due_.clear();  // (its memory kept: a pass's end allocates nothing)
    return true;
}

uint32_t RenderSync::order(VkCommandBuffer cmd, const Image* const* images, uint32_t count) {
    if (unordered_.empty()) return 0;
    const Image* now[kAttachments];
    uint32_t n = 0, total = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (!images[i] || !take(unordered_, images[i])) continue;
        now[n++] = images[i], ++total;
        if (n == kAttachments) record(cmd, now, n, false), n = 0;
    }
    if (n) record(cmd, now, n, false);
    return total;
}

// - Nothing recorded since the last barrier: the engine often waits again on what it has just waited for.
// - Only draws since then, and nothing but the open pass's own attachments still owed (shaders store nothing to
//   memory: recompile.cpp refuses it): the pass's end does it. Ending the pass here would store and load its
//   attachments and drain the GPU for nothing. A target an earlier pass rendered (the engine binds the next
//   targets, waits, then samples the last ones) needs the barrier before this pass's draws.
RenderSync::Ask RenderSync::wait_all() {
    if (idle_) return Ask::nothing;
    if (in_pass_ && !outside_ && std::all_of(rendered_.begin(), rendered_.end(), [&](const Image* x) { return attached(x); }))
        return all_due_ = true, Ask::at_pass_end;
    return Ask::now;
}

RenderSync::Ask RenderSync::flush(const Image* x) {
    if (!has(rendered_, x)) return Ask::nothing;  // (readable since the last barrier)
    if (!attached(x)) return Ask::now;
    add(due_, x);
    return Ask::at_pass_end;
}

void RenderSync::make_readable(VkCommandBuffer cmd, const Image* const* targets, uint32_t count) {
    record(cmd, targets, count, true);
    for (uint32_t i = 0; i < count; ++i) take(rendered_, targets[i]), take(unordered_, targets[i]);
}

}  // namespace d1::nb
