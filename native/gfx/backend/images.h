// The native backend's images: Vulkan images in device memory (gpu_memory.h), created straight into
// their layout at rest, and destroyed with their views. The renderer's images extend
// nb::Image with what they keep about one.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>

#include "descriptors.h"
#include "gpu_memory.h"

namespace d1::nb {

// A sampled view and its bindless slot (id 0: the placeholder; dim: gcn::TexDim; kind: 0 float, 1 uint, 2 sint).
struct ViewHandle {
    VkImageView view = VK_NULL_HANDLE;
    uint16_t id = 0;
    uint8_t dim = 0;
    uint8_t kind = 0;
    bool filterable = true;
};
bool is_sint_format(VkFormat f);
bool is_int_format(VkFormat f);

struct Image {
    VkImage image = VK_NULL_HANDLE;
    Alloc mem;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 1, h = 1, d = 1, layers = 1, levels = 1;
    bool depth = false, stencil = false, cube = false, is3d = false;
    // The layout its sampled views name, and what every command buffer finds and leaves it in (render_sync.h moves it
    // away and back). GENERAL: it is in no other, ever (textures, the window's images, and every image where the
    // driver promises that GENERAL costs nothing).
    VkImageLayout rest = VK_IMAGE_LAYOUT_GENERAL;
    std::atomic<bool> local_read{false};  // a draw has read it as an input attachment while it rendered to it
    VkImageLayout as(VkImageLayout wanted) const { return rest == VK_IMAGE_LAYOUT_GENERAL ? rest : wanted; }
    // While a pass writes it.
    VkImageLayout rendered() const {
        return as(depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                  : local_read.load(std::memory_order_relaxed) ? VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    }
    VkImageView attachment = VK_NULL_HANDLE;
    VkImageAspectFlags att_aspect = 0;  // attachment view made when first rendered to (0: none)
    std::unordered_map<uint64_t, VkImageView> slice_attachments;
    std::unordered_map<uint64_t, ViewHandle> views;  // sampled views, by (type, swizzle, base level, aspect)
};

struct ImageDesc {
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t w = 1, h = 1, d = 1, layers = 1, levels = 1;
    bool cube = false, is3d = false, depth = false, stencil = false;
    bool target = false;  // rendered to: it changes layout with its use, where the driver gains from it
};

// Time spent in the driver (ns), for the renderer's statistics.
struct ImageTimes { uint64_t create = 0, memory = 0, bind = 0; };

class Images {
public:
    void init(const vk::Context& ctx, GpuMemory& memory, Bindless& bindless) { ctx_ = &ctx, memory_ = &memory, bindless_ = &bindless; }
    void choose_layouts();  // once the device is open
    VkFormatProperties format_props(VkFormat f);
    // Makes img (an empty one) the image desc describes; the change to its layout at rest is recorded into
    // cmd. False when the driver or the memory refused it (img left empty). Under the caller's lock.
    bool create(Image& img, const ImageDesc& desc, VkCommandBuffer cmd, ImageTimes& times);
    // Destroys its views (sampled: their slots back), image and memory.
    void destroy(Image& img);
    // A sampled view of img (made once per type, swizzle, base level and aspect) in a bindless slot; the
    // placeholder of its binding when the driver or the table refuses it.
    ViewHandle sampled_view(Image& img, VkImageViewType type, VkComponentMapping comp, uint32_t base_level,
                            bool depth_aspect, bool stencil_aspect);
    // What a pass draws into: img's first level, of a 3D image one slice. Made once.
    VkImageView attachment_view(Image& img, uint32_t slice = 0);
    // It is there already: attachment_view needs no lock then (a 3D image has one for each slice: not told).
    static bool attachment_view_made(Image& img) { return !img.is3d && std::atomic_ref(img.attachment).load(std::memory_order_acquire); }
    uint64_t view_create_failed = 0;  // (statistics)

private:
    const vk::Context* ctx_ = nullptr;
    GpuMemory* memory_ = nullptr;
    Bindless* bindless_ = nullptr;
    bool depth_layouts_ = false, color_layouts_ = false;
    std::mutex fmt_m_;
    std::unordered_map<uint32_t, VkFormatProperties> fmt_props_;
};

}  // namespace d1::nb
