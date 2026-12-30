#pragma once
// A picture drawn over a window's image by a pixel shader that changes its colours: the brightness curve, the HDR10 encoding
// (display_output.h). The shader reads the picture at binding 0 and takes {origin, 1 / size, a value} as push constants.
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

#include "../vk/vk.h"

namespace d1::ng {
using namespace vk;

class FullscreenPass {
public:
    explicit FullscreenPass(std::span<const uint32_t> pixel_shader) : fs_(pixel_shader) {}
    struct Rect {
        int32_t x, y;
        uint32_t w, h;
    };
    // The targets are going (the GPU idle).
    void forget_targets(VkDevice device) {
        for (VkImageView& v : views_) vkDestroyImageView(device, v, nullptr), v = VK_NULL_HANDLE;
    }

    // `source` (in GENERAL) over `rect` of `target` (in its colour attachment layout; black around it). slot: one of `slots`
    // whose last use the GPU has finished.
    bool draw(VkDevice device, VkPipelineCache cache, VkCommandBuffer cmd, VkImageView source, VkImage target, VkFormat format,
              VkExtent2D extent, Rect rect, float value, uint32_t slot, uint32_t slots) {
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
        const float push[5] = {float(rect.x), float(rect.y), 1.0f / float(rect.w), 1.0f / float(rect.h), value};
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
        vkCmdDraw(cmd, 3, 1, 0, 0);
        vkCmdEndRendering(cmd);
        return true;
    }

private:
    bool make(VkDevice device, VkPipelineCache cache, VkFormat format, uint32_t slots) {
        if (pipeline_ && format == format_) return slots <= sets_.size();
        if (layout_ && !failed_) return remake(device, cache, format);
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

        failed_ = false;
        return remake(device, cache, format);
    }
    // The pipeline, for a target of `format` (the GPU is idle when a window changes its own).
    bool remake(VkDevice device, VkPipelineCache cache, VkFormat format) {
        if (pipeline_) vkDestroyPipeline(device, std::exchange(pipeline_, VK_NULL_HANDLE), nullptr);
        failed_ = true;
        static const uint32_t kVs[] = {
#include "fullscreen_vs.inc"
        };
        VkPipelineShaderStageCreateInfo stages[2]{};
        for (int i = 0; i < 2; ++i) {
            VkShaderModuleCreateInfo smi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            smi.codeSize = i ? fs_.size_bytes() : sizeof kVs, smi.pCode = i ? fs_.data() : kVs;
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
        const bool made = vkCreateGraphicsPipelines(device, cache, 1, &gci, nullptr, &pipeline_) == VK_SUCCESS;
        for (auto& s : stages) vkDestroyShaderModule(device, s.module, nullptr);
        if (!made) return pipeline_ = VK_NULL_HANDLE, false;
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
    std::span<const uint32_t> fs_;
};

}  // namespace d1::ng
