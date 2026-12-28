#pragma once
// The descriptor sets that name draws' constant buffers. A recording takes them one after another (ConstantSets); they
// come in small blocks out of one store that all recordings share (ConstantSetStore), and go back to it when the GPU is
// done with the recording: as many exist as the frames in flight need, not each recording's most.
// (Ordinary sets, not pushed descriptors: Intel's Arc driver, 101.9261, lost part of a push, B0366, and is suspected of
// losing whole ones, B0368.)
#include <cstdlib>
#include <memory>
#include <mutex>
#include <vector>

#include "../vk/vk.h"

namespace d1::nb {

// The flashing test's second start file (this branch only): the constants as storage buffers, another path in the GPU.
inline bool constants_as_storage() { static const bool on = std::getenv("D1_CONSTANTS_STORAGE") != nullptr; return on; }
inline VkDescriptorType constant_type() { return constants_as_storage() ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; }

class ConstantSetStore {
public:
    static constexpr uint32_t kBindings = 32;  // the vertex stage's 16 slots, then the pixel stage's
    static constexpr uint32_t kBlock = 64;     // the sets taken at once
    struct Block { VkDescriptorSet sets[kBlock]; };

    bool init(VkDevice device) {
        VkDescriptorSetLayoutBinding b[kBindings]{};
        for (uint32_t i = 0; i < kBindings; ++i)
            b[i] = {i, constant_type(), 1, VkShaderStageFlags(i < 16 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT), nullptr};
        VkDescriptorSetLayoutCreateInfo ci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        ci.bindingCount = kBindings, ci.pBindings = b;
        device_ = device;
        return vk::vkCreateDescriptorSetLayout(device, &ci, nullptr, &layout_) == VK_SUCCESS;
    }
    VkDescriptorSetLayout layout() const { return layout_; }

    // A block no recording and no GPU work uses; null: no memory for one.
    Block* take() {
        std::lock_guard<std::mutex> l(m_);
        if (free_.empty()) return make();
        Block* b = free_.back();
        free_.pop_back();
        return b;
    }
    void give(std::vector<Block*>& blocks) {
        if (blocks.empty()) return;
        std::lock_guard<std::mutex> l(m_);
        free_.insert(free_.end(), blocks.begin(), blocks.end());
        blocks.clear();
    }

private:
    Block* make() {
        const VkDescriptorPoolSize size{constant_type(), kBlock * kBindings};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pi.maxSets = kBlock, pi.poolSizeCount = 1, pi.pPoolSizes = &size;
        VkDescriptorPool pool = VK_NULL_HANDLE;
        if (vk::vkCreateDescriptorPool(device_, &pi, nullptr, &pool) != VK_SUCCESS) return nullptr;
        const std::vector<VkDescriptorSetLayout> layouts(kBlock, layout_);
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool = pool, ai.descriptorSetCount = kBlock, ai.pSetLayouts = layouts.data();
        auto b = std::make_unique<Block>();
        if (vk::vkAllocateDescriptorSets(device_, &ai, b->sets) != VK_SUCCESS) {
            vk::vkDestroyDescriptorPool(device_, pool, nullptr);
            return nullptr;
        }
        all_.push_back(std::move(b));
        return all_.back().get();
    }
    VkDevice device_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout layout_ = VK_NULL_HANDLE;
    std::mutex m_;
    std::vector<std::unique_ptr<Block>> all_;  // (they and their pools live as long as the device)
    std::vector<Block*> free_;
};

// One recording's sets, taken by the thread that records it.
class ConstantSets {
public:
    // A set not used in this recording yet; null: no memory for one.
    VkDescriptorSet take(ConstantSetStore& store) {
        if (left_ == 0) {
            ConstantSetStore::Block* b = store.take();
            if (!b) return VK_NULL_HANDLE;
            blocks_.push_back(b), left_ = ConstantSetStore::kBlock;
        }
        return blocks_.back()->sets[--left_];
    }
    // The GPU has finished the recording.
    void give_back(ConstantSetStore& store) { store.give(blocks_), left_ = 0; }

private:
    std::vector<ConstantSetStore::Block*> blocks_;
    uint32_t left_ = 0;  // the sets of the last block not taken
};

}  // namespace d1::nb
