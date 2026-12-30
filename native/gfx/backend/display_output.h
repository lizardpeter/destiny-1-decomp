#pragma once
// The presented frame into the window's image, when it wasn't rendered there (window_frames.h): letterboxed to keep its aspect ratio, copied, or drawn through the
// gamma of the game's brightness setting (P0088) when that isn't the default. Notices (display_notice.h) go over it. For a
// window in HDR10 all of that goes into a picture of its own first, which is then encoded for the display (B0402).
#include <algorithm>
#include <cstring>
#include <utility>
#include <vector>

#include "display_notice.h"
#include "fullscreen_pass.h"
#include "../vk/vk.h"

namespace d1::ng {
using namespace vk;

class DisplayOutput {
public:
    struct Source {
        VkImage image;  // in layout GENERAL, not an sRGB format (its bytes are what is shown)
        VkImageView view;  // only for a gamma
        uint32_t w, h;
    };
    struct Target {
        VkImage image;
        VkFormat format;
        VkExtent2D extent;
        float hdr_white = 0;  // an HDR10 window: the nits of the frame's white; 0: a window that takes the frame's bytes
    };
    // slot: one of `slots` whose last use the GPU has finished.
    // False: the gamma couldn't be drawn (the window stays black).
    bool record(const Context& ctx, VkPipelineCache cache, VkCommandBuffer cmd, Source from, Target to, float gamma, uint32_t slot,
                uint32_t slots) {
        if (to.hdr_white > 0) return record_hdr10(ctx, cache, cmd, from, to, gamma, slot, slots);
        ++frame_;
        return compose(ctx, cache, cmd, from, to, gamma, slot, slots, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    }
    // Over a frame rendered in the window's image itself (in GENERAL), which is ready to be shown after it.
    void finish(const Context& ctx, VkCommandBuffer cmd, Target to, uint32_t slots) { ++frame_, notice(ctx, cmd, to, VK_IMAGE_LAYOUT_GENERAL, slots, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR); }
    // The window's images are going (the GPU idle).
    void forget_targets(VkDevice device) {
        gamma_.forget_targets(device), hdr10_.forget_targets(device), drop_canvas(device);
    }

    static void black(VkCommandBuffer cmd, VkImage image, VkImageLayout layout) {
        constexpr VkClearColorValue none{};
        constexpr VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, image, layout, &none, 1, &all);
    }
    // An image of the window from one layout to another (UNDEFINED: what is in it is let go).
    static void transition(VkCommandBuffer cmd, VkImage image, VkImageLayout before, VkImageLayout after) {
        VkImageMemoryBarrier2 ib{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ib.srcStageMask = ib.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        ib.srcAccessMask = before == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_2_MEMORY_WRITE_BIT;
        ib.dstAccessMask = after == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR ? 0 : VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        ib.oldLayout = before, ib.newLayout = after;
        ib.srcQueueFamilyIndex = ib.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        ib.image = image;
        ib.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        di.imageMemoryBarrierCount = 1, di.pImageMemoryBarriers = &ib;
        vkCmdPipelineBarrier2(cmd, &di);
    }

private:
    struct Rect {
        int32_t x, y;
        uint32_t w, h;
    };
    // The frame and the notices over it, in the frame's own bytes; the target is left in `end`.
    bool compose(const Context& ctx, VkPipelineCache cache, VkCommandBuffer cmd, Source from, Target to, float gamma, uint32_t slot,
                 uint32_t slots, VkImageLayout end) {
        const VkDevice device = ctx.device;
        // the largest rectangle with the source's aspect ratio
        const double sa = double(from.w) / from.h, da = double(to.extent.width) / to.extent.height;
        uint32_t w = to.extent.width, h = to.extent.height;
        if (sa > da) h = uint32_t(w / sa + 0.5);
        else w = uint32_t(h * sa + 0.5);
        const Rect rect{int32_t(to.extent.width - w) / 2, int32_t(to.extent.height - h) / 2, w, h};
        if (gamma != 1.0f) {
            constexpr VkImageLayout kDraw = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            transition(cmd, to.image, VK_IMAGE_LAYOUT_UNDEFINED, kDraw);
            const bool drawn = gamma_.draw(device, cache, cmd, from.view, to.image, to.format, to.extent, {rect.x, rect.y, rect.w, rect.h}, gamma, slot, slots);
            notice(ctx, cmd, to, kDraw, slots, end);
            return drawn;
        }
        constexpr VkImageLayout kCopy = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        transition(cmd, to.image, VK_IMAGE_LAYOUT_UNDEFINED, kCopy);
        if (w != to.extent.width || h != to.extent.height) {
            black(cmd, to.image, kCopy);
            transition(cmd, to.image, kCopy, kCopy);
        }
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[1] = {int32_t(from.w), int32_t(from.h), 1};
        b.dstOffsets[0] = {rect.x, rect.y, 0};
        b.dstOffsets[1] = {rect.x + int32_t(w), rect.y + int32_t(h), 1};
        vkCmdBlitImage(cmd, from.image, VK_IMAGE_LAYOUT_GENERAL, to.image, kCopy, 1, &b,
                       w == from.w && h == from.h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        notice(ctx, cmd, to, kCopy, slots, end);
        return true;
    }
    bool record_hdr10(const Context& ctx, VkPipelineCache cache, VkCommandBuffer cmd, Source from, Target to, float gamma, uint32_t slot,
                      uint32_t slots) {
        ++frame_;
        constexpr VkImageLayout kDraw = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        // (one for all frames: the GPU makes them one after another)
        const bool there = canvas_.image || make_canvas(ctx, to.extent);
        const bool composed = there && compose(ctx, cache, cmd, from, {canvas_.image, kCanvas, to.extent}, gamma, slot, slots, VK_IMAGE_LAYOUT_GENERAL);
        transition(cmd, to.image, VK_IMAGE_LAYOUT_UNDEFINED, kDraw);
        const bool drawn = there && hdr10_.draw(ctx.device, cache, cmd, canvas_.view, to.image, to.format, to.extent,
                                                {0, 0, to.extent.width, to.extent.height}, to.hdr_white, slot, slots);
        transition(cmd, to.image, kDraw, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        return composed && drawn;
    }
    bool make_canvas(const Context& ctx, VkExtent2D size) {
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D, ii.format = kCanvas, ii.extent = {size.width, size.height, 1};
        ii.mipLevels = ii.arrayLayers = 1, ii.samples = VK_SAMPLE_COUNT_1_BIT, ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        if (vkCreateImage(ctx.device, &ii, nullptr, &canvas_.image) != VK_SUCCESS) return canvas_.image = VK_NULL_HANDLE, false;
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(ctx.device, canvas_.image, &need);
        canvas_.memory = memory(ctx, need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = canvas_.image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = kCanvas;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (canvas_.memory && vkBindImageMemory(ctx.device, canvas_.image, canvas_.memory, 0) == VK_SUCCESS &&
            vkCreateImageView(ctx.device, &vi, nullptr, &canvas_.view) == VK_SUCCESS)
            return true;
        drop_canvas(ctx.device);
        return false;
    }
    void drop_canvas(VkDevice device) {
        if (canvas_.view) vkDestroyImageView(device, canvas_.view, nullptr);
        if (canvas_.image) vkDestroyImage(device, canvas_.image, nullptr);
        if (canvas_.memory) vkFreeMemory(device, canvas_.memory, nullptr);
        canvas_ = {};
    }
    // The panel and the notice of the moment over the target, which goes from `layout` to `end`.
    void notice(const Context& ctx, VkCommandBuffer cmd, Target to, VkImageLayout layout, uint32_t slots, VkImageLayout end) {
        // (what was let go of `slots` frames ago is in no command buffer any more)
        for (size_t i = 0; i < old_.size();)
            if (frame_ - old_[i].last > slots) destroy(ctx.device, old_[i]), old_[i] = old_.back(), old_.pop_back();
            else ++i;
        const std::shared_ptr<const Notice> panel = notices().panel();
        const Notices::Shown now = notices().now(Notices::Clock::now());
        const std::shared_ptr<const Notice> sheet = notices().sheet();
        const uint32_t ww = to.extent.width, wh = to.extent.height;
        put(ctx, cmd, to, layout, slots, panel_, panel, panel ? notice_place(panel->w, panel->h, 1, ww, wh) : NoticePlace{});
        put(ctx, cmd, to, layout, slots, card_, now.notice, now.notice ? notice_place(now.notice->w, now.notice->h, now.part, ww, wh, panel ? panel->h + 16 : 0) : NoticePlace{});
        put(ctx, cmd, to, layout, slots, sheet_, sheet, sheet ? sheet_place(sheet->w, sheet->h, ww, wh) : NoticePlace{});
        transition(cmd, to.image, layout, end);
    }
    struct Card {
        std::shared_ptr<const Notice> shown;  // what is in the image
        uint32_t w = 0, h = 0;
        VkImage image = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE;  // a picture for each slot and one more, taken in turn
        VkDeviceMemory image_memory = VK_NULL_HANDLE, buffer_memory = VK_NULL_HANDLE;
        uint8_t* bytes = nullptr;
        uint64_t uploads = 0, last = 0;
    };
    void put(const Context& ctx, VkCommandBuffer cmd, Target to, VkImageLayout& layout, uint32_t slots, Card& card,
             const std::shared_ptr<const Notice>& n, NoticePlace p) {
        if (n != card.shown) {
            // (an image of the same size is used again: the panel's changes often)
            if (card.buffer && (!n || n->pixels_w != card.w || n->pixels_h != card.h)) drop(card);
            if (n && !upload(ctx, cmd, *n, card, slots + 1)) drop(card);
            card.shown = n;
        }
        if (!card.image || !n) return;
        constexpr VkImageLayout kCopy = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        const auto seen = p.w ? int32_t(uint64_t(card.w) * p.w / p.full) : 0;
        if (seen <= 0) return;
        transition(cmd, to.image, layout, kCopy);
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[1] = {seen, int32_t(card.h), 1};
        b.dstOffsets[0] = {p.x, p.y, 0};
        b.dstOffsets[1] = {p.x + int32_t(p.w), p.y + int32_t(p.h), 1};
        vkCmdBlitImage(cmd, card.image, VK_IMAGE_LAYOUT_GENERAL, to.image, kCopy, 1, &b, VK_FILTER_LINEAR);
        layout = kCopy;
    }
    void drop(Card& c) {
        c.last = frame_;
        if (c.image || c.buffer) old_.push_back(c);
        c = {};
    }
    static void destroy(VkDevice device, const Card& c) {
        if (c.image) vkDestroyImage(device, c.image, nullptr);
        if (c.buffer) vkDestroyBuffer(device, c.buffer, nullptr);
        if (c.image_memory) vkFreeMemory(device, c.image_memory, nullptr);
        if (c.buffer_memory) vkFreeMemory(device, c.buffer_memory, nullptr);  // (unmaps it)
    }
    static VkDeviceMemory memory(const Context& ctx, const VkMemoryRequirements& need, VkMemoryPropertyFlags flags) {
        for (uint32_t i = 0; i < ctx.memory.memoryTypeCount; ++i) {
            if (!(need.memoryTypeBits >> i & 1) || (ctx.memory.memoryTypes[i].propertyFlags & flags) != flags) continue;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            ai.allocationSize = need.size, ai.memoryTypeIndex = i;
            VkDeviceMemory m;
            if (vkAllocateMemory(ctx.device, &ai, nullptr, &m) == VK_SUCCESS) return m;
        }
        return VK_NULL_HANDLE;
    }
    static bool make(const Context& ctx, const Notice& n, Card& c, uint32_t pictures) {
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = n.rgba.size() * pictures, bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        if (vkCreateBuffer(ctx.device, &bi, nullptr, &c.buffer) != VK_SUCCESS) return c.buffer = VK_NULL_HANDLE, false;
        VkMemoryRequirements need;
        vkGetBufferMemoryRequirements(ctx.device, c.buffer, &need);
        c.buffer_memory = memory(ctx, need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        void* bytes;
        if (!c.buffer_memory || vkBindBufferMemory(ctx.device, c.buffer, c.buffer_memory, 0) != VK_SUCCESS ||
            vkMapMemory(ctx.device, c.buffer_memory, 0, VK_WHOLE_SIZE, 0, &bytes) != VK_SUCCESS)
            return false;
        c.bytes = static_cast<uint8_t*>(bytes);
        VkImageCreateInfo ii{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ii.imageType = VK_IMAGE_TYPE_2D, ii.format = VK_FORMAT_R8G8B8A8_UNORM, ii.extent = {n.pixels_w, n.pixels_h, 1};
        ii.mipLevels = ii.arrayLayers = 1, ii.samples = VK_SAMPLE_COUNT_1_BIT, ii.tiling = VK_IMAGE_TILING_OPTIMAL;
        ii.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        if (vkCreateImage(ctx.device, &ii, nullptr, &c.image) != VK_SUCCESS) return c.image = VK_NULL_HANDLE, false;
        vkGetImageMemoryRequirements(ctx.device, c.image, &need);
        c.image_memory = memory(ctx, need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (!c.image_memory || vkBindImageMemory(ctx.device, c.image, c.image_memory, 0) != VK_SUCCESS) return false;
        c.w = n.pixels_w, c.h = n.pixels_h;
        return true;
    }
    // The notice into the card's image. At most one a frame: with a picture for each slot and one more, the one written
    // now is read by no frame the GPU still has. False: it can't be shown.
    static bool upload(const Context& ctx, VkCommandBuffer cmd, const Notice& n, Card& c, uint32_t pictures) {
        if (!n.pixels_w || !n.pixels_h || n.rgba.size() != size_t(n.pixels_w) * n.pixels_h * 4) return false;
        if (!c.image && !make(ctx, n, c, pictures)) return false;
        const VkDeviceSize at = c.uploads++ % pictures * n.rgba.size();
        std::memcpy(c.bytes + at, n.rgba.data(), n.rgba.size());
        transition(cmd, c.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.bufferOffset = at;
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, copy.imageExtent = {n.pixels_w, n.pixels_h, 1};
        vkCmdCopyBufferToImage(cmd, c.buffer, c.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(cmd, c.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
        return true;
    }

    static constexpr VkFormat kCanvas = VK_FORMAT_B8G8R8A8_UNORM;
    struct Canvas {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
    } canvas_;
    static constexpr uint32_t kGammaFs[] = {
#include "display_gamma_fs.inc"
    };
    static constexpr uint32_t kHdr10Fs[] = {
#include "display_hdr10_fs.inc"
    };
    FullscreenPass gamma_{kGammaFs}, hdr10_{kHdr10Fs};

    uint64_t frame_ = 0;
    Card card_, panel_, sheet_;
    std::vector<Card> old_;
};

}  // namespace d1::ng
