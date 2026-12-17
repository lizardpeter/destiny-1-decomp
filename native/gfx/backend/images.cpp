// The native backend's images (images.h).
#include "images.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <unordered_set>

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace d1::vk;
using d1::log;
namespace {
uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace

VkFormatProperties Images::format_props(VkFormat f) {
    std::lock_guard lk(fmt_m_);
    auto it = fmt_props_.find(uint32_t(f));
    if (it != fmt_props_.end()) return it->second;
    VkFormatProperties p{};
    vkGetPhysicalDeviceFormatProperties(ctx_->gpu, f, &p);
    fmt_props_[uint32_t(f)] = p;
    return p;
}

bool Images::create(Image& img_, const ImageDesc& desc, VkCommandBuffer cmd, ImageTimes& times) {
    Image* const img = &img_;
    const VkFormat f = desc.format;
    const uint32_t w = desc.w, h = desc.h, d = desc.d, layers = desc.layers, levels = desc.levels;
    const bool cube = desc.cube, is3d = desc.is3d, depth = desc.depth, stencil = desc.stencil;
    img->format = f, img->w = w, img->h = h, img->d = d, img->layers = layers, img->levels = levels;
    img->cube = cube, img->is3d = is3d, img->depth = depth, img->stencil = stencil;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ici.flags = (cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0) | VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT |
                (is3d ? VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT : 0);
    ici.imageType = is3d ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ici.format = f;
    ici.extent = {w, h, is3d ? d : 1};
    ici.mipLevels = levels;
    ici.arrayLayers = is3d ? 1 : layers;
    ici.samples = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling = VK_IMAGE_TILING_OPTIMAL;
    ici.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    const bool bc = f >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && f <= VK_FORMAT_BC7_SRGB_BLOCK;
    // only what this GPU supports for the format (asking for more is invalid: drivers may
    // then produce garbage)
    const VkFormatFeatureFlags ff = format_props(f).optimalTilingFeatures;
    if (depth) ici.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    else if (!bc && (ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT))
        ici.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;  // (local reads)
    {
        static std::mutex lm;
        static std::unordered_set<int> told;
        const char* why = !(ff & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? "cannot be sampled"
                        : depth && !(ff & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) ? "cannot be a depth target"
                        : !(ff & VK_FORMAT_FEATURE_TRANSFER_DST_BIT) ? "cannot be copied to"
                        : nullptr;
        std::lock_guard lk(lm);
        if (why && told.insert(int(f)).second) log("native renderer: image format %d %s on this GPU", int(f), why);
        if (!depth && !bc && !(ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) && told.insert(int(f) | 1 << 30).second)
            log("native renderer: image format %d cannot be rendered to on this GPU (textures only)", int(f));
    }
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    const uint64_t t0 = now_ns();
    if (const VkResult r = vkCreateImage(ctx_->device, &ici, nullptr, &img->image); r != VK_SUCCESS) {
        static std::atomic<int> told{0};
        if (told++ < 20) log("native renderer: vkCreateImage failed (%d): format %d %ux%ux%u, %u levels, %u layers", int(r), int(f), w, h, d, levels, layers);
        return false;
    }
    VkMemoryDedicatedRequirements dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &dedicated};
    VkImageMemoryRequirementsInfo2 info{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2};
    info.image = img->image;
    vkGetImageMemoryRequirements2(ctx_->device, &info, &req);
    const uint64_t t1 = now_ns();
    times.create += t1 - t0;
    img->mem = memory_->image_memory(req.memoryRequirements, img->image, dedicated.requiresDedicatedAllocation, dedicated.prefersDedicatedAllocation);
    times.memory += now_ns() - t1;
    if (!img->mem.mem) {
        static int logged = 0;
        if (logged++ < 5) log("native renderer: out of GPU memory for a %ux%u image (%.0f MiB in use)", w, h,
                              double(memory_->used()) / 1048576.0);
        vkDestroyImage(ctx_->device, img->image, nullptr);
        img->image = VK_NULL_HANDLE;
        return false;
    }
    const uint64_t tb = now_ns();
    const VkResult bound = vkBindImageMemory(ctx_->device, img->image, img->mem.mem, img->mem.offset);
    times.bind += now_ns() - tb;
    if (bound != VK_SUCCESS) {
        log("native renderer: vkBindImageMemory failed (%d)", int(bound));
        destroy(*img);
        return false;
    }
    // straight to GENERAL, where every image lives
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img->image;
    b.subresourceRange = {depth ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT | (stencil ? VK_IMAGE_ASPECT_STENCIL_BIT : 0))
                                : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT),
                          0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.imageMemoryBarrierCount = 1;
    di.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cmd, &di);
    // the attachment view waits until the image is rendered to: most images are textures, and
    // making views is slow on some drivers
    if (!bc && !is3d) img->att_aspect = b.subresourceRange.aspectMask;
    return true;
}

void Images::destroy(Image& img) {
    for (auto& [k, v] : img.slice_attachments)
        if (v) vkDestroyImageView(ctx_->device, v, nullptr);
    img.slice_attachments.clear();
    if (img.attachment) vkDestroyImageView(ctx_->device, img.attachment, nullptr);
    img.attachment = VK_NULL_HANDLE;
    if (img.image) vkDestroyImage(ctx_->device, img.image, nullptr);
    img.image = VK_NULL_HANDLE;
    memory_->free(img.mem);
}

}  // namespace d1::nb
