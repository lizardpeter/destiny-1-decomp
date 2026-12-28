// The late camera latch on the GPU (camera_latch.h).
#include "camera_latch.h"

#include <algorithm>
#include <cstring>

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
using namespace vk;
namespace {
const uint32_t kShader[] = {
#include "camera_latch_cs.inc"
};
constexpr uint32_t kBindings = 5;
struct Push { uint32_t frame, first, count; };
static_assert(sizeof(LatchRow) == 112 && sizeof(LatchFrame) == 32);

void barrier(VkCommandBuffer cmd, VkPipelineStageFlags2 after, VkAccessFlags2 wrote, VkPipelineStageFlags2 before, VkAccessFlags2 reads) {
    VkMemoryBarrier2 mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, after, wrote, before, reads};
    VkDependencyInfo di{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cmd, &di);
}
}  // namespace

CameraLatch& camera_latch() {
    static CameraLatch& l = *new CameraLatch;
    return l;
}

bool CameraLatch::open(const Context& ctx, GpuMemory& memory, VkBuffer constants, uint64_t base, uint64_t size) {
    base_ = base, size_ = size;
    const auto refuse = [](const char* what) { return log("native renderer: no late latch on the GPU: %s", what), false; };
    if (size > ctx.props.limits.maxStorageBufferRange) return refuse("the constant memory is larger than a storage buffer");
    const uint64_t a = std::max<uint64_t>(ctx.props.limits.minStorageBufferOffsetAlignment, 256);
    const auto up = [a](uint64_t v) { return (v + a - 1) / a * a; };
    frames_at_ = up(64), rows_at_ = up(frames_at_ + kSlots * sizeof(LatchFrame));
    const auto make = [&](uint64_t bytes, VkMemoryPropertyFlags required, VkMemoryPropertyFlags preferred, VkBuffer& b) -> VkDeviceMemory {
        VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        ci.size = bytes, ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        if (vkCreateBuffer(ctx.device, &ci, nullptr, &b) != VK_SUCCESS) return VK_NULL_HANDLE;
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(ctx.device, b, &req);
        const VkDeviceMemory mem = memory.allocate(req, required, preferred);
        return mem && vkBindBufferMemory(ctx.device, b, mem, 0) == VK_SUCCESS ? mem : VK_NULL_HANDLE;
    };
    // (the totals are read by the GPU while the input thread writes them: coherent, and cached so that it reads the cache)
    const VkDeviceMemory host = make(rows_at_ + kSlots * kSlotBytes,
                                     VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, shared_);
    if (!host || !make(kSlots * 16, 0, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, turns_)) return refuse("no memory");
    void* mapped = nullptr;
    if (vkMapMemory(ctx.device, host, 0, VK_WHOLE_SIZE, 0, &mapped) != VK_SUCCESS) return refuse("its memory can't be mapped");
    mapped_ = static_cast<uint8_t*>(mapped);
    std::memset(mapped_, 0, rows_at_);

    VkDescriptorSetLayoutBinding b[kBindings]{};
    for (uint32_t i = 0; i < kBindings; ++i) b[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    si.bindingCount = kBindings, si.pBindings = b;
    if (vkCreateDescriptorSetLayout(ctx.device, &si, nullptr, &set_) != VK_SUCCESS) return refuse("its layout");
    // A set for each scene slot, written once: what it names stays.
    const VkDescriptorPoolSize room{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, kSlots * kBindings};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = kSlots, pi.poolSizeCount = 1, pi.pPoolSizes = &room;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    if (vkCreateDescriptorPool(ctx.device, &pi, nullptr, &pool) != VK_SUCCESS) return refuse("its descriptor pool");
    VkDescriptorSetLayout layouts[kSlots];
    std::fill(layouts, layouts + kSlots, set_);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool, ai.descriptorSetCount = kSlots, ai.pSetLayouts = layouts;
    if (vkAllocateDescriptorSets(ctx.device, &ai, sets_) != VK_SUCCESS) return refuse("its descriptor sets");
    for (uint32_t slot = 0; slot < kSlots; ++slot) {
        const VkDescriptorBufferInfo bi[kBindings] = {{shared_, 0, 8}, {shared_, frames_at_, kSlots * sizeof(LatchFrame)}, {turns_, 0, VK_WHOLE_SIZE},
                                                      {shared_, rows_at_ + slot * kSlotBytes, kSlotBytes}, {constants, 0, size}};
        VkWriteDescriptorSet w[kBindings];
        for (uint32_t i = 0; i < kBindings; ++i) {
            w[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w[i].dstSet = sets_[slot], w[i].dstBinding = i, w[i].descriptorCount = 1, w[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, w[i].pBufferInfo = &bi[i];
        }
        vkUpdateDescriptorSets(ctx.device, kBindings, w, 0, nullptr);
    }
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo li{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    li.setLayoutCount = 1, li.pSetLayouts = &set_, li.pushConstantRangeCount = 1, li.pPushConstantRanges = &range;
    if (vkCreatePipelineLayout(ctx.device, &li, nullptr, &layout_) != VK_SUCCESS) return refuse("its pipeline layout");
    VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = sizeof kShader, mi.pCode = kShader;
    VkShaderModule module = VK_NULL_HANDLE;
    if (vkCreateShaderModule(ctx.device, &mi, nullptr, &module) != VK_SUCCESS) return refuse("its shader");
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
    ci.layout = layout_;
    const VkResult r = vkCreateComputePipelines(ctx.device, VK_NULL_HANDLE, 1, &ci, nullptr, &pipeline_);
    vkDestroyShaderModule(ctx.device, module, nullptr);
    if (r != VK_SUCCESS) return refuse("its pipeline");
    ready_.store(true, std::memory_order_release);
    const int64_t now = mouse_now();
    std::memcpy(mapped_, &now, 8);
    log("native renderer: late latch on the GPU ready");
    return true;
}

void CameraLatch::mouse(int32_t x, int32_t y) {
    const int64_t v = int64_t(uint64_t(uint32_t(x)) | uint64_t(uint32_t(y)) << 32);
    mouse_.store(v, std::memory_order_release);
    if (ready()) __atomic_store_n(reinterpret_cast<int64_t*>(mapped_), v, __ATOMIC_RELEASE);  // (both halves at once)
}

uint32_t CameraLatch::begin(const LatchFrame& f) {
    const uint32_t slot = next_.fetch_add(1) % kSlots;
    std::memcpy(mapped_ + frames_at_ + slot * sizeof f, &f, sizeof f);
    used_[slot] = 0, decided_[slot] = false;
    return slot;
}

LatchRow* CameraLatch::rows(uint32_t slot, const void* list, uint32_t n, const float* const* addresses) {
    for (uint32_t i = 0; i < n; ++i)
        if (const uint64_t at = uint64_t(addresses[i]) - base_; at >= size_ || at % 16) return nullptr;
    const uint32_t first = used_[slot].fetch_add(n);
    if (first + n > kRows) {
        used_[slot] = kRows;
        static std::atomic<int> told{0};
        if (told++ < 4) log("native renderer: BLOCKER: the late latch has no room for a scene's constants");
        return nullptr;
    }
    LatchRow* const r = reinterpret_cast<LatchRow*>(mapped_ + rows_at_ + slot * kSlotBytes) + first;
    for (uint32_t i = 0; i < n; ++i) r[i].to = uint32_t((uint64_t(addresses[i]) - base_) / 16);
    std::lock_guard l(m_);
    auto& ranges = open_[list];
    if (!ranges.empty() && ranges.back().slot == slot && ranges.back().first + ranges.back().count == first) ranges.back().count += n;
    else ranges.push_back({slot, first, n});
    return r;
}
void CameraLatch::recorded(const void* list, uint32_t handle) {
    std::lock_guard l(m_);
    const auto at = open_.find(list);
    if (at == open_.end()) return;
    if (handle != UINT32_MAX) closed_[handle] = std::move(at->second);
    open_.erase(at);
}
void CameraLatch::dropped(uint32_t handle) {
    std::lock_guard l(m_);
    closed_.erase(handle);
}
bool CameraLatch::due(const std::vector<uint32_t>& handles) {
    std::lock_guard l(m_);
    return !closed_.empty() && std::any_of(handles.begin(), handles.end(), [&](uint32_t h) { return closed_.count(h) != 0; });
}

void CameraLatch::dispatch(VkCommandBuffer cmd, uint32_t slot, uint32_t first, uint32_t count) const {
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, 0, 1, &sets_[slot], 0, nullptr);
    const Push push{slot, first, count};
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
    vkCmdDispatch(cmd, std::max(1u, (count + 63) / 64), 1, 1);
}

void CameraLatch::record(VkCommandBuffer cmd, const std::vector<uint32_t>& handles) {
    std::vector<Range> ranges;
    {
        std::lock_guard l(m_);
        for (uint32_t h : handles)
            if (const auto at = closed_.find(h); at != closed_.end()) {
                ranges.insert(ranges.end(), at->second.begin(), at->second.end());
                closed_.erase(at);
            }
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
    // The turn is decided once, when the GPU has done everything before the scene's first lists, and holds for the frame.
    bool decides = false;
    for (const Range& r : ranges)
        if (!decided_[r.slot].exchange(true)) dispatch(cmd, r.slot, 0, 0), decides = true;
    if (decides) barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT);
    for (const Range& r : ranges) dispatch(cmd, r.slot, r.first, r.count);
    barrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT);
}

}  // namespace d1::nb

namespace d1 {
uint32_t native_latch_scene(const nb::LatchFrame& frame) { return nb::camera_latch().begin(frame); }
}  // namespace d1
