#pragma once
// The presented frame into the window's image: letterboxed to keep its aspect ratio, copied, or drawn through the
// gamma of the game's brightness setting (P0088) when that isn't the default.
#include <algorithm>
#include <vector>

#include "vk/vk.h"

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
    };
    // slot: one of `slots` whose last use the GPU has finished.
    // False: the gamma couldn't be drawn (the window stays black).
    bool record(VkDevice device, VkPipelineCache cache, VkCommandBuffer cmd, Source from, Target to, float gamma, uint32_t slot,
                uint32_t slots) {
        // the largest rectangle with the source's aspect ratio
        const double sa = double(from.w) / from.h, da = double(to.extent.width) / to.extent.height;
        uint32_t w = to.extent.width, h = to.extent.height;
        if (sa > da) h = uint32_t(w / sa + 0.5);
        else w = uint32_t(h * sa + 0.5);
        const Rect rect{int32_t(to.extent.width - w) / 2, int32_t(to.extent.height - h) / 2, w, h};
        if (gamma != 1.0f) {
            constexpr VkImageLayout kDraw = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            transition(cmd, to.image, VK_IMAGE_LAYOUT_UNDEFINED, kDraw);
            const bool drawn = draw(device, cache, cmd, from.view, to.image, to.format, to.extent, rect, gamma, slot, slots);
            transition(cmd, to.image, kDraw, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
            return drawn;
        }
        constexpr VkImageLayout kCopy = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        transition(cmd, to.image, VK_IMAGE_LAYOUT_UNDEFINED, kCopy);
        if (w != to.extent.width || h != to.extent.height) {
            const VkClearColorValue black{};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cmd, to.image, kCopy, &black, 1, &all);
            transition(cmd, to.image, kCopy, kCopy);
        }
        VkImageBlit b{};
        b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        b.srcOffsets[1] = {int32_t(from.w), int32_t(from.h), 1};
        b.dstOffsets[0] = {rect.x, rect.y, 0};
        b.dstOffsets[1] = {rect.x + int32_t(w), rect.y + int32_t(h), 1};
        vkCmdBlitImage(cmd, from.image, VK_IMAGE_LAYOUT_GENERAL, to.image, kCopy, 1, &b,
                       w == from.w && h == from.h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
        transition(cmd, to.image, kCopy, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        return true;
    }
    // The window's images are going (the GPU idle).
    void forget_targets(VkDevice device) {
        for (VkImageView& v : views_) vkDestroyImageView(device, v, nullptr), v = VK_NULL_HANDLE;
    }

private:
    struct Rect {
        int32_t x, y;
        uint32_t w, h;
    };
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
    // The frame through a gamma curve into `target` (in its colour attachment layout).
    bool draw(VkDevice device, VkPipelineCache cache, VkCommandBuffer cmd, VkImageView source, VkImage target, VkFormat format,
              VkExtent2D extent, Rect rect, float gamma, uint32_t slot, uint32_t slots) {
        if (!make(device, cache, format, slots)) return false;
        VkImageView& view = views_[slot];
        if (view) vkDestroyImageView(device, view, nullptr), view = VK_NULL_HANDLE;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = target, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = format;
        vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vi, nullptr, &view) != VK_SUCCESS) return false;
        const VkDescriptorImageInfo image{sampler_, source, VK_IMAGE_LAYOUT_GENERAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = sets_[slot], write.descriptorCount = 1, write.pImageInfo = &image;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);

        VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        color.imageView = view, color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;  // (black bars)
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea.extent = extent, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &color;
        vkCmdBeginRendering(cmd, &ri);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &sets_[slot], 0, nullptr);
        const VkViewport viewport{float(rect.x), float(rect.y), float(rect.w), float(rect.h), 0, 1};
        const VkRect2D scissor{{rect.x, rect.y}, {rect.w, rect.h}};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        const float push[5] = {float(rect.x), float(rect.y), 1.0f / float(rect.w), 1.0f / float(rect.h), gamma};
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        return true;
    }

    bool make(VkDevice device, VkPipelineCache cache, VkFormat format, uint32_t slots) {
        if (pipeline_) return format == format_ && slots <= sets_.size();
        if (failed_) return false;
        failed_ = true;  // (until all of it is there)
        VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
        sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if (vkCreateSampler(device, &sci, nullptr, &sampler_) != VK_SUCCESS) return false;
        const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
        VkDescriptorSetLayoutCreateInfo dli{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        dli.bindingCount = 1, dli.pBindings = &binding;
        VkDescriptorSetLayout set_layout;
        if (vkCreateDescriptorSetLayout(device, &dli, nullptr, &set_layout) != VK_SUCCESS) return false;
        const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, slots};
        VkDescriptorPoolCreateInfo dpi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        dpi.maxSets = slots, dpi.poolSizeCount = 1, dpi.pPoolSizes = &size;
        VkDescriptorPool pool;
        if (vkCreateDescriptorPool(device, &dpi, nullptr, &pool) != VK_SUCCESS) return false;
        const std::vector<VkDescriptorSetLayout> layouts(slots, set_layout);
        sets_.resize(slots), views_.assign(slots, VK_NULL_HANDLE);
        VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dai.descriptorPool = pool, dai.descriptorSetCount = slots, dai.pSetLayouts = layouts.data();
        if (vkAllocateDescriptorSets(device, &dai, sets_.data()) != VK_SUCCESS) return false;
        const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 5 * sizeof(float)};
        VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pli.setLayoutCount = 1, pli.pSetLayouts = &set_layout, pli.pushConstantRangeCount = 1, pli.pPushConstantRanges = &push;
        if (vkCreatePipelineLayout(device, &pli, nullptr, &layout_) != VK_SUCCESS) return false;

        static const uint32_t kVs[] = {
#include "fullscreen_vs.inc"
        };
        static const uint32_t kFs[] = {
#include "display_gamma_fs.inc"
        };
        VkPipelineShaderStageCreateInfo stages[2]{};
        for (int i = 0; i < 2; ++i) {
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize = i ? sizeof kFs : sizeof kVs, smi.pCode = i ? kFs : kVs;
            stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT, stages[i].pName = "main";
            if (vkCreateShaderModule(device, &smi, nullptr, &stages[i].module) != VK_SUCCESS) return false;
        }
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount = vp.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.polygonMode = VK_POLYGON_MODE_FILL, rs.cullMode = VK_CULL_MODE_NONE, rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState all{};
        all.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount = 1, cb.pAttachments = &all;
        const VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dy.dynamicStateCount = 2, dy.pDynamicStates = dynamic;
        VkPipelineRenderingCreateInfo rci{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
        rci.colorAttachmentCount = 1, rci.pColorAttachmentFormats = &format;
        VkGraphicsPipelineCreateInfo gci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &rci};
        gci.stageCount = 2, gci.pStages = stages, gci.pVertexInputState = &vi, gci.pInputAssemblyState = &ia;
        gci.pViewportState = &vp, gci.pRasterizationState = &rs, gci.pMultisampleState = &ms, gci.pColorBlendState = &cb;
        gci.pDynamicState = &dy, gci.layout = layout_;
        if (vkCreateGraphicsPipelines(device, cache, 1, &gci, nullptr, &pipeline_) != VK_SUCCESS) return false;
        for (auto& s : stages) vkDestroyShaderModule(device, s.module, nullptr);
        format_ = format;
        failed_ = false;
        return true;
    }

    VkSampler sampler_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    VkFormat format_ = VK_FORMAT_UNDEFINED;
    std::vector<VkDescriptorSet> sets_;
    std::vector<VkImageView> views_;
    bool failed_ = false;
};

}  // namespace d1::ng
