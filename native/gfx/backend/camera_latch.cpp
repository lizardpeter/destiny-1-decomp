// The late camera latch (camera_latch.h).
#include "camera_latch.h"

#include <cstring>

namespace d1 { void log(const char* fmt, ...); }

namespace d1::nb {
static_assert(sizeof(LatchRow) == 112);

CameraLatch& camera_latch() {
    static CameraLatch& l = *new CameraLatch;
    return l;
}

uint32_t CameraLatch::begin(const LatchFrame& f) {
    const uint32_t i = next_.fetch_add(1) % kSlots;
    Slot& s = slots_[i];
    if (!s.rows) s.rows.reset(new LatchRow[kRows]);
    s.frame = f, s.used = 0, s.decided = false;
    return i;
}

LatchRow* CameraLatch::rows(uint32_t slot, const void* list, uint32_t n, const float* const* addresses) {
    for (uint32_t i = 0; i < n; ++i)
        if (const uint64_t at = uint64_t(addresses[i]) - base_; at >= size_ || at % 16) return nullptr;
    Slot& s = slots_[slot];
    const uint32_t first = s.used.fetch_add(n);
    if (first + n > kRows) {
        s.used = kRows;
        static std::atomic<int> told{0};
        if (told++ < 4) log("native renderer: BLOCKER: the late latch has no room for a scene's constants");
        return nullptr;
    }
    LatchRow* const r = s.rows.get() + first;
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

void CameraLatch::apply(uint32_t handle) {
    std::vector<Range> ranges;
    {
        std::lock_guard l(m_);
        const auto at = closed_.find(handle);
        if (at == closed_.end()) return;
        ranges = std::move(at->second);
        closed_.erase(at);
    }
    for (const Range& range : ranges) {
        Slot& s = slots_[range.slot];
        if (!s.decided) {
            int32_t x = s.frame.counts[0], y = s.frame.counts[1];
            if (const auto totals = totals_.load()) totals(x, y);
            latch_turn(s.frame, x, y, s.turn), s.decided = true;
        }
        if (s.turn[0] == 0 && s.turn[1] == 0) continue;  // (what is there is right to the bit)
        for (uint32_t i = range.first; i < range.first + range.count; ++i) {
            alignas(16) float v[4];
            latch_value(s.rows[i], s.turn, v);
            std::memcpy(reinterpret_cast<void*>(base_ + uint64_t(s.rows[i].to) * 16), v, sizeof v);
        }
    }
}

}  // namespace d1::nb

namespace d1 {
uint32_t native_latch_scene(const nb::LatchFrame& frame) { return nb::camera_latch().begin(frame); }
}  // namespace d1
