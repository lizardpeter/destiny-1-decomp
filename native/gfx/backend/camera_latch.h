// The late camera latch (P0147, docs/late-latch.md): right before a frame's scene is handed to the GPU its camera is turned by
// what the mouse did since it was made. The game's constants are where the GPU reads them (one block of memory), and those
// that depend on the scene's camera are few: each is handed over here as a row that says what it is for any small turn, and
// is written in place just before the submission. What is written before a submission is what the GPU sees; what is written
// while it runs need not be (B0395), so nothing here is left for the GPU to look up.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "latch_row.h"

namespace d1::nb {

class CameraLatch {
public:
    // The mouse's totals (device counts, wrapping), asked at each submission. None: no turn.
    void mouse_from(void (*totals)(int32_t& x, int32_t& y)) { totals_ = totals; }
    // The game's constant memory, at `base`, `size` bytes.
    void open(uint64_t base, uint64_t size) { base_ = base, size_ = size; }
    // A scene that may be turned: its slot (reused after kSlots scenes), for rows.
    uint32_t begin(const LatchFrame& f);
    // Room for n rows of scene `slot`, written before the list `list` ends; addresses[i]: the constant each is for (its
    // value for no turn is there already). Null: none is left, or not the game's constant memory. Any thread.
    LatchRow* rows(uint32_t slot, const void* list, uint32_t n, const float* const* addresses);
    // The list became the submission slot `handle` (UINT32_MAX: nothing was recorded); that one won't be submitted.
    void recorded(const void* list, uint32_t handle);
    void dropped(uint32_t handle);
    // The GPU queue's thread, right before the list is submitted. The turn is decided at a scene's
    // first list and holds for all of them.
    void apply(uint32_t handle);

private:
    static constexpr uint32_t kSlots = 8, kRows = 32768;  // (a slot's; some 2,000 are used in a patrol)
    struct Range { uint32_t slot, first, count; };
    struct Slot {
        LatchFrame frame;
        std::unique_ptr<LatchRow[]> rows;
        std::atomic<uint32_t> used{0};
        bool decided = false;
        float turn[2] = {};
    } slots_[kSlots];
    std::atomic<void (*)(int32_t&, int32_t&)> totals_{nullptr};
    uint64_t base_ = 0, size_ = 0;
    std::atomic<uint32_t> next_{0};
    std::mutex m_;
    std::unordered_map<const void*, std::vector<Range>> open_;
    std::unordered_map<uint32_t, std::vector<Range>> closed_;
};
CameraLatch& camera_latch();

}  // namespace d1::nb
