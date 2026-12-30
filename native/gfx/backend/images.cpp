// The native backend's images (images.h).
#include "images.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <unordered_set>

#include "gcn.h"

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace d1::vk;
using d1::log;
namespace {
uint64_t mix(uint64_t h, uint64_t v) {
    h = (h * 0xC2B2AE3D27D4EB4Full + v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 31);
}
uint64_t now_ns() {
    return uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}
}  // namespace

bool is_sint_format(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_SINT: case VK_FORMAT_R16_SINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R32G32_SINT: case VK_FORMAT_R8G8B8A8_SINT:
    case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32G32B32A32_SINT: case VK_FORMAT_A2B10G10R10_SINT_PACK32:
        return true;
    default:
        return false;
    }
}

bool is_int_format(VkFormat f) {
    switch (f) {
    case VK_FORMAT_R8_UINT: case VK_FORMAT_R8_SINT: case VK_FORMAT_R16_UINT: case VK_FORMAT_R16_SINT:
    case VK_FORMAT_R32_UINT: case VK_FORMAT_R32_SINT: case VK_FORMAT_R8G8_UINT: case VK_FORMAT_R8G8_SINT:
    case VK_FORMAT_R16G16_UINT: case VK_FORMAT_R16G16_SINT: case VK_FORMAT_R32G32_UINT: case VK_FORMAT_R32G32_SINT:
    case VK_FORMAT_R8G8B8A8_UINT: case VK_FORMAT_R8G8B8A8_SINT: case VK_FORMAT_R16G16B16A16_UINT:
    case VK_FORMAT_R16G16B16A16_SINT: case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_R32G32B32A32_SINT:
    case VK_FORMAT_A2B10G10R10_UINT_PACK32:
        return true;
    default:
        return false;
    }
}

VkFormatProperties Images::format_props(VkFormat f) {
    std::lock_guard lk(fmt_m_);
    auto it = fmt_props_.find(uint32_t(f));
    if (it != fmt_props_.end()) return it->second;
    VkFormatProperties p{};
    vkGetPhysicalDeviceFormatProperties(ctx_->gpu, f, &p);
    fmt_props_[uint32_t(f)] = p;
    return p;
}

void Images::choose_layouts() {
    const char* const general = std::getenv("D1_NG_GENERAL_LAYOUT");
    depth_layouts_ = general ? !std::atoi(general) : !ctx_->unified_layouts;
    color_layouts_ = depth_layouts_ && ctx_->unused_attachments;  // (one its pass only samples is left out of the pass, or it would need a layout for both)
    log("native renderer: render targets in the layout of their use: depth %s, colour %s", depth_layouts_ ? "yes" : "no", color_layouts_ ? "yes" : "no");
}

bool Images::create(Image& img_, const ImageDesc& desc, VkCommandBuffer cmd, ImageTimes& times) {
    Image* const img = &img_;
    const VkFormat f = desc.format;
    const uint32_t w = desc.w, h = desc.h, d = desc.d, layers = desc.layers, levels = desc.levels;
    const bool cube = desc.cube, is3d = desc.is3d, depth = desc.depth, stencil = desc.stencil;
    img->format = f, img->w = w, img->h = h, img->d = d, img->layers = layers, img->levels = levels;
    img->cube = cube, img->is3d = is3d, img->depth = depth, img->stencil = stencil;
    img->rest = !desc.target || !(depth ? depth_layouts_ : color_layouts_) ? VK_IMAGE_LAYOUT_GENERAL
                : depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkImageCreateInfo ici{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    // (every view has the image's own format: said to be mutable, a target would lose its compression on most GPUs)
    ici.flags = (cube ? VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT : 0) | (is3d ? VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT : 0);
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
    // straight to its layout at rest
    VkImageMemoryBarrier2 b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    b.newLayout = img->rest;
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
    for (auto& [k, v] : img.views) {
        if (v.id) bindless_->remove_view(v.id, v.dim, v.kind);
        if (v.view) vkDestroyImageView(ctx_->device, v.view, nullptr);
    }
    img.views.clear();
    for (auto& [k, v] : img.slice_attachments)
        if (v) vkDestroyImageView(ctx_->device, v, nullptr);
    img.slice_attachments.clear();
    if (img.attachment) vkDestroyImageView(ctx_->device, img.attachment, nullptr);
    img.attachment = VK_NULL_HANDLE;
    if (img.image) vkDestroyImage(ctx_->device, img.image, nullptr);
    img.image = VK_NULL_HANDLE;
    memory_->free(img.mem);
}

VkImageView Images::attachment_view(Image& img, uint32_t slice) {
    VkImageView& view = img.is3d ? img.slice_attachments[slice] : img.attachment;
    if (const VkImageView made = std::atomic_ref(view).load(std::memory_order_acquire); made || !(img.is3d || img.att_aspect)) return made;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img.image, vci.viewType = VK_IMAGE_VIEW_TYPE_2D, vci.format = img.format;
    vci.subresourceRange = {img.is3d ? VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT) : img.att_aspect, 0, 1, img.is3d ? slice : 0, 1};
    VkImageView made = VK_NULL_HANDLE;
    vkCreateImageView(ctx_->device, &vci, nullptr, &made);
    std::atomic_ref(view).store(made, std::memory_order_release);
    return made;
}

ViewHandle Images::sampled_view(Image& img_, VkImageViewType type, VkComponentMapping comp, uint32_t base_level,
                                bool depth_aspect, bool stencil_aspect) {
    Image* const img = &img_;
    if (img->is3d) type = VK_IMAGE_VIEW_TYPE_3D;
    if (type == VK_IMAGE_VIEW_TYPE_CUBE && (!img->cube || img->layers < 6)) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    if (type == VK_IMAGE_VIEW_TYPE_3D && !img->is3d) type = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    const uint64_t key = mix(mix(mix(type, uint64_t(comp.r) | uint64_t(comp.g) << 8 | uint64_t(comp.b) << 16 |
                                               uint64_t(comp.a) << 24),
                                 base_level),
                             uint64_t(depth_aspect) | uint64_t(stencil_aspect) << 1);
    auto it = img->views.find(key);
    if (it != img->views.end()) return it->second;
    VkImageViewCreateInfo vci{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vci.image = img->image;
    vci.viewType = type;
    vci.format = img->format;
    vci.components = img->depth ? VkComponentMapping{} : comp;
    const uint32_t lvl = std::min(base_level, img->levels - 1);
    vci.subresourceRange = {stencil_aspect ? VkImageAspectFlags(VK_IMAGE_ASPECT_STENCIL_BIT)
                            : img->depth   ? VkImageAspectFlags(VK_IMAGE_ASPECT_DEPTH_BIT)
                                           : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT),
                            lvl, img->levels - lvl, 0,
                            type == VK_IMAGE_VIEW_TYPE_CUBE ? 6u
                            : type == VK_IMAGE_VIEW_TYPE_2D || type == VK_IMAGE_VIEW_TYPE_3D ? 1u
                                                                                            : img->layers};
    VkImageView v = VK_NULL_HANDLE;
    const VkResult view_result = vkCreateImageView(ctx_->device, &vci, nullptr, &v);
    const uint8_t dim = type == VK_IMAGE_VIEW_TYPE_2D       ? uint8_t(gcn::TexDim::Tex2D)
                      : type == VK_IMAGE_VIEW_TYPE_2D_ARRAY ? uint8_t(gcn::TexDim::Tex2DArray)
                      : type == VK_IMAGE_VIEW_TYPE_3D       ? uint8_t(gcn::TexDim::Tex3D)
                                                            : uint8_t(gcn::TexDim::Cube);
    const uint8_t kind = stencil_aspect ? 1u
                       : img->depth     ? 0u
                       : is_int_format(img->format) ? (is_sint_format(img->format) ? 2u : 1u)
                                                    : 0u;
    const bool filterable = !stencil_aspect && (format_props(img->format).optimalTilingFeatures &
                                                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT) != 0;
    if (view_result != VK_SUCCESS || !v) {
        if (++view_create_failed <= 32) log("native renderer: sampled view creation failed (%d), format %d, type %d, mip %u",
            int(view_result), int(img->format), int(type), base_level);
        return {bindless_->placeholder(uint32_t(dim) * 3 + kind), 0, dim, kind, kind == 0};
    }
    const uint16_t id = bindless_->add_view(v, dim, kind, img->rest);
    if (!id) {
        vkDestroyImageView(ctx_->device, v, nullptr);
        return {bindless_->placeholder(uint32_t(dim) * 3 + kind), 0, dim, kind, kind == 0};
    }
    ViewHandle vh{v, id, dim, kind, filterable};
    img->views[key] = vh;
    return vh;
}

}  // namespace d1::nb
