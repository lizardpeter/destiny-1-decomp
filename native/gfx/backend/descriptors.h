// The native backend's bindless descriptor table (set 0): per (dimension, kind) an array of sampled
// image views (bindings 0-11) and one array of samplers (binding 12). Slot 0 of every array, and every
// slot not in use, holds the placeholder (a cleared 1x1 view, a default sampler).
#pragma once
#include <cstdint>
#include <mutex>

#include "backend/descriptor_slots.h"
#include "recompile.h"
#include "vk/vk.h"

namespace d1::nb {

class Bindless {
public:
    // placeholders: per binding the view unused slots show (dimension * 3 + kind), and the sampler.
    bool init(const vk::Context& ctx, const VkImageView* placeholders, VkSampler placeholder_sampler);
    VkDescriptorSetLayout layout() const { return layout_; }
    VkDescriptorSet set() const { return set_; }
    VkImageView placeholder(uint32_t binding) const { return placeholders_[binding]; }
    // A slot for a view (0: none left), and back (after the last submission that used it).
    uint16_t add_view(VkImageView v, uint8_t dim, uint8_t kind, VkImageLayout layout);
    void remove_view(uint16_t id, uint8_t dim, uint8_t kind);
    // A slot for a sampler, kept for the run (0: none left).
    uint16_t add_sampler(VkSampler s);

    struct Usage { uint32_t live = 0, busiest = 0, peak = 0, samplers = 0; };
    Usage usage();
    uint64_t view_exhausted = 0, sampler_exhausted = 0;  // (statistics)

private:
    const vk::Context* ctx_ = nullptr;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkImageView placeholders_[gcn::kBindlessImageBindings] = {};
    std::mutex m_;
    ng::DescriptorSlots<gcn::kBindlessImageBindings, gcn::kMaxBindlessViews> view_slots_;
    uint16_t next_sampler_ = 1;
};

}  // namespace d1::nb
