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
VkImageMemoryBarrier2 of_image(const Image& x, const VkMemoryBarrier2& when, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = when.srcStageMask, b.srcAccessMask = when.srcAccessMask;
    b.dstStageMask = when.dstStageMask, b.dstAccessMask = when.dstAccessMask;
    b.oldLayout = from, b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = x.image;
    b.subresourceRange = {VkImageAspectFlags(!x.depth ? VK_IMAGE_ASPECT_COLOR_BIT
                                             : x.stencil ? VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT),
                          0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    return b;
}
void record(VkCommandBuffer cmd, const VkMemoryBarrier2* all, const std::vector<VkImageMemoryBarrier2>& images) {
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = all ? 1 : 0, di.pMemoryBarriers = all;
    di.imageMemoryBarrierCount = uint32_t(images.size()), di.pImageMemoryBarriers = images.data();
    vkCmdPipelineBarrier2(cmd, &di);
}
}  // namespace

bool RenderSync::attached(const Image* x) const {
    return in_pass_ && std::find(attachments_, attachments_ + kAttachments, x) != attachments_ + kAttachments;
}

VkImageLayout RenderSync::layout(const Image* x) const {
    for (const Held& h : held_)
        if (h.image == x) return h.layout;
    return x->rest;
}

void RenderSync::move(const Image* x, VkImageLayout to) {
    std::erase_if(held_, [&](const Held& h) { return h.image == x; });
    if (to != x->rest) held_.push_back({x, to});
}

void RenderSync::uploaded(const Image* x) { move(x, x->rest); }

void RenderSync::barrier(VkCommandBuffer cmd) {
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barriers_.clear();
    for (const Held& h : held_) barriers_.push_back(of_image(*h.image, b, h.layout, h.image->rest));
    record(cmd, &b, barriers_);
    idle_ = true, in_pass_ = outside_ = all_due_ = false;
    rendered_.clear(), due_.clear(), unordered_.clear(), held_.clear();
}

void RenderSync::finish(VkCommandBuffer cmd) {
    if (!held_.empty()) barrier(cmd);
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
        barriers_.clear();
        for (const Held& h : held_) barriers_.push_back(of_image(*h.image, b, h.layout, h.image->rest));
        record(cmd, &b, barriers_);
        all_due_ = false;
        rendered_.clear(), due_.clear(), unordered_.clear(), held_.clear();
        return true;
    }
    if (due_.empty()) return false;
    make_readable(cmd, due_.data(), uint32_t(due_.size()));
    due_.clear();  // (its memory kept: a pass's end allocates nothing)
    return true;
}

uint32_t RenderSync::order(VkCommandBuffer cmd, const Use* uses, uint32_t count) {
    barriers_.clear();
    for (const Use* u = uses; u != uses + count; ++u) {
        if (!u->image) continue;
        const Image& x = *u->image;
        const VkImageLayout from = layout(&x);
        if (!take(unordered_, &x) && from == u->layout) continue;
        // (read where it lies, by a pass that attaches it: as readable as a flush leaves it)
        const bool to_shaders = from != u->layout && (u->layout == x.rest || u->layout == VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL);
        VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
        after_attachments(b, to_shaders);
        if (from != u->layout) {  // the change writes the image: after the reads of it, and copies
            b.srcStageMask |= kShaderStages | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, b.srcAccessMask |= VK_ACCESS_2_TRANSFER_WRITE_BIT;
            if (u->layout == VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ) b.dstAccessMask |= VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT, b.dstStageMask |= VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            if (u->layout == x.rest) take(rendered_, &x);
            move(&x, u->layout);
        }
        barriers_.push_back(of_image(x, b, u->discard ? VK_IMAGE_LAYOUT_UNDEFINED : from, u->layout));
    }
    if (!barriers_.empty()) record(cmd, nullptr, barriers_);
    return uint32_t(barriers_.size());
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
    VkMemoryBarrier2 b{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    after_attachments(b, true);
    barriers_.clear();
    for (uint32_t i = 0; i < count; ++i) {
        const Image* const x = targets[i];
        barriers_.push_back(of_image(*x, b, layout(x), x->rest));
        take(rendered_, x), take(unordered_, x), move(x, x->rest);
    }
    if (count) record(cmd, nullptr, barriers_);
}

}  // namespace d1::nb
