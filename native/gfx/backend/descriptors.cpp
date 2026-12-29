// The native backend's bindless descriptor table (descriptors.h).
#include "descriptors.h"

#include <vector>

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace d1::vk;

bool Bindless::init(const vk::Context& ctx, const VkImageView* placeholders, VkSampler placeholder_sampler) {
    ctx_ = &ctx;
    for (uint32_t b = 0; b < gcn::kBindlessImageBindings; ++b) placeholders_[b] = placeholders[b];
    const VkDescriptorPoolSize sizes[] = {
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, gcn::kBindlessImageBindings * gcn::kMaxBindlessViews},
        {VK_DESCRIPTOR_TYPE_SAMPLER, gcn::kMaxBindlessSamplers},
    };
    VkDescriptorPoolCreateInfo dpci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dpci.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    dpci.maxSets = 4;
    dpci.poolSizeCount = 2;
    dpci.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(ctx.device, &dpci, nullptr, &pool_) != VK_SUCCESS) {
        log("native renderer: failed to create bindless descriptor pool");
        return false;
    }
    VkDescriptorSetLayoutBinding bindings[13]{};
    VkDescriptorBindingFlags bflags[13]{};
    const VkDescriptorBindingFlags uab = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                         VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                         VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    const VkShaderStageFlags stages = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    for (uint32_t b = 0; b < gcn::kBindlessImageBindings; ++b) {
        bindings[b] = {b, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, gcn::kMaxBindlessViews, stages, nullptr};
        bflags[b] = uab;
    }
    bindings[gcn::kBindlessSamplerBinding] = {gcn::kBindlessSamplerBinding, VK_DESCRIPTOR_TYPE_SAMPLER,
                                              gcn::kMaxBindlessSamplers, stages, nullptr};
    bflags[gcn::kBindlessSamplerBinding] = uab;
    VkDescriptorSetLayoutBindingFlagsCreateInfo bfci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO};
    bfci.bindingCount = 13;
    bfci.pBindingFlags = bflags;
    VkDescriptorSetLayoutCreateInfo slci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &bfci};
    slci.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    slci.bindingCount = 13;
    slci.pBindings = bindings;
    if (vkCreateDescriptorSetLayout(ctx.device, &slci, nullptr, &layout_) != VK_SUCCESS) {
        log("native renderer: failed to create bindless descriptor set layout");
        return false;
    }
    VkDescriptorSetAllocateInfo dsai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    dsai.descriptorPool = pool_;
    dsai.descriptorSetCount = 1;
    dsai.pSetLayouts = &layout_;
    if (vkAllocateDescriptorSets(ctx.device, &dsai, &set_) != VK_SUCCESS) {
        log("native renderer: failed to allocate bindless descriptor set");
        return false;
    }
    // every slot of every image array its placeholder view, every sampler slot the placeholder sampler
    VkWriteDescriptorSet writes[13]{};
    std::vector<VkDescriptorImageInfo> img_infos[gcn::kBindlessImageBindings];
    for (uint32_t b = 0; b < gcn::kBindlessImageBindings; ++b) {
        img_infos[b].assign(gcn::kMaxBindlessViews, {VK_NULL_HANDLE, placeholders_[b], VK_IMAGE_LAYOUT_GENERAL});
        writes[b] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, b, 0, gcn::kMaxBindlessViews,
                     VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, img_infos[b].data(), nullptr, nullptr};
    }
    std::vector<VkDescriptorImageInfo> smp_infos(gcn::kMaxBindlessSamplers, {placeholder_sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL});
    writes[12] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, gcn::kBindlessSamplerBinding, 0, gcn::kMaxBindlessSamplers,
                  VK_DESCRIPTOR_TYPE_SAMPLER, smp_infos.data(), nullptr, nullptr};
    vkUpdateDescriptorSets(ctx.device, 13, writes, 0, nullptr);
    return true;
}

uint16_t Bindless::add_view(VkImageView v, uint8_t dim, uint8_t kind, VkImageLayout layout) {
    if (!v || !set_) return 0;
    std::lock_guard lk(m_);
    const uint32_t binding = uint32_t(dim) * 3 + uint32_t(kind);
    const uint16_t id = view_slots_.acquire(binding);
    if (!id) {
        if (++view_exhausted <= 8) log("native renderer: sampled descriptor binding %u exhausted (%u live)", binding, view_slots_.live(binding));
        return 0;
    }
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, v, layout};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, binding, id, 1,
                           VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(ctx_->device, 1, &w, 0, nullptr);
    return id;
}

void Bindless::remove_view(uint16_t id, uint8_t dim, uint8_t kind) {
    if (!id || !set_) return;
    std::lock_guard lk(m_);
    const uint32_t binding = uint32_t(dim) * 3 + uint32_t(kind);
    VkDescriptorImageInfo ii{VK_NULL_HANDLE, placeholders_[binding], VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, binding, id, 1,
                           VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(ctx_->device, 1, &w, 0, nullptr);
    view_slots_.release(binding, id);
}

uint16_t Bindless::add_sampler(VkSampler s) {
    uint16_t id = 0;
    {
        std::lock_guard lk(m_);
        if (set_ && next_sampler_ < gcn::kMaxBindlessSamplers) id = next_sampler_++;
    }
    if (!id) {
        if (++sampler_exhausted <= 8) log("native renderer: sampler descriptors exhausted");
        return 0;
    }
    VkDescriptorImageInfo ii{s, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set_, gcn::kBindlessSamplerBinding,
                           id, 1, VK_DESCRIPTOR_TYPE_SAMPLER, &ii, nullptr, nullptr};
    vkUpdateDescriptorSets(ctx_->device, 1, &w, 0, nullptr);
    return id;
}

Bindless::Usage Bindless::usage() {
    std::lock_guard lk(m_);
    Usage u;
    for (uint32_t i = 0; i < gcn::kBindlessImageBindings; ++i) {
        u.live += view_slots_.live(i);
        if (view_slots_.peak(i) > u.peak) u.peak = view_slots_.peak(i), u.busiest = i;
    }
    u.samplers = uint32_t(next_sampler_ - 1);
    return u;
}

}  // namespace d1::nb
