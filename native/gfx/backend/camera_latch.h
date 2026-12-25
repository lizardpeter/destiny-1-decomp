// The late camera latch on the GPU (P0147, docs/late-latch.md): just before the GPU draws a frame's scene it reads how far
// the mouse went since the frame's camera was made and turns the camera by that. The game's constants are where the GPU
// reads them (one block of memory), and those that depend on the scene's camera are few: each is handed over here as a
// row that says what it is for any small turn, and a compute shader (camera_latch.comp) writes them in place.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "gpu_memory.h"
#include "latch_row.h"

namespace d1::nb {

class CameraLatch {
public:
    // constants: the game's constant memory (at `base`, `size` bytes), a storage buffer. False (logged): no latch.
    bool open(const vk::Context& ctx, GpuMemory& memory, VkBuffer constants, uint64_t base, uint64_t size);
    bool ready() const { return ready_.load(std::memory_order_acquire); }
    // The mouse moved: its totals from now on (device counts, wrapping). The input thread; at any time.
    void mouse(int32_t x, int32_t y);
    int64_t mouse_now() const { return mouse_.load(std::memory_order_acquire); }  // x in the low half, y in the high

    // A scene that may be turned: its slot (reused after kSlots scenes), for rows.
    uint32_t begin(const LatchFrame& f);
    // Room for n rows of scene `slot`, written before the list `list` ends; addresses[i]: the constant each is for (its
    // value for no turn is there already). Null: none is left, or not the game's constant memory. Any thread.
    LatchRow* rows(uint32_t slot, const void* list, uint32_t n, const float* const* addresses);
    // The list became the submission slot `handle` (UINT32_MAX: nothing was recorded); that one won't be submitted.
    void recorded(const void* list, uint32_t handle);
    void dropped(uint32_t handle);
    // The GPU queue's thread: whether these lists have rows, and then what writes them, before the lists run.
    bool due(const std::vector<uint32_t>& handles);
    void record(VkCommandBuffer cmd, const std::vector<uint32_t>& handles);

private:
    static constexpr uint32_t kSlots = 8, kRows = 32768;  // (a slot's; some 2,000 are used in a patrol)
    static constexpr uint64_t kSlotBytes = uint64_t(kRows) * sizeof(LatchRow);
    struct Range { uint32_t slot, first, count; };
    void dispatch(VkCommandBuffer cmd, uint32_t slot, uint32_t first, uint32_t count) const;

    const vk::Context* ctx_ = nullptr;
    std::atomic<bool> ready_{false};
    VkBuffer shared_ = VK_NULL_HANDLE, turns_ = VK_NULL_HANDLE, constants_ = VK_NULL_HANDLE;
    uint64_t base_ = 0, size_ = 0, frames_at_ = 0, rows_at_ = 0;
    uint8_t* mapped_ = nullptr;  // shared_: the totals, the frames, the rows
    VkDescriptorSetLayout set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkPipeline pipeline_ = VK_NULL_HANDLE;
    std::atomic<int64_t> mouse_{0};
    std::atomic<uint32_t> next_{0}, used_[kSlots]{};
    std::atomic<bool> decided_[kSlots]{};
    std::mutex m_;
    std::unordered_map<const void*, std::vector<Range>> open_;
    std::unordered_map<uint32_t, std::vector<Range>> closed_;
};
CameraLatch& camera_latch();

}  // namespace d1::nb
