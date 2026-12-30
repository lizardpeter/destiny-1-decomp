#pragma once
#include "../backend/latch_row.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <vector>

namespace d1::dx12 {

// The engine publishes a scene once and hands its ticket to multiple
// recording threads. Tickets from earlier submissions must fail closed.
class CameraScenes {
    static constexpr uint32_t capacity = 64;
    std::array<nb::LatchFrame, capacity> frames{};
    struct Turn { bool decided = false; float by[2] = {}; };
    std::array<Turn, capacity> turns{};
    std::atomic<uint32_t> used{0};
    uint32_t base = 0;
public:
    void reset() {
        base = (base + capacity) & 0x7fffffffu;
        used = 0;
        turns.fill({});
    }
    uint32_t add(const nb::LatchFrame& frame) {
        const auto index = used.fetch_add(1, std::memory_order_relaxed);
        if (index >= capacity) return UINT32_MAX;
        frames[index] = frame;
        return base + index;
    }
    const nb::LatchFrame* get(uint32_t ticket) const {
        const auto index = ticket - base;
        return index < capacity && index < used.load(std::memory_order_relaxed) ? &frames[index] : nullptr;
    }
    // Yaw and pitch of a scene, decided at its first use since reset(); null: an old ticket.
    const float* turn(uint32_t ticket, int32_t x, int32_t y) {
        const nb::LatchFrame* const f = get(ticket);
        if (!f) return nullptr;
        Turn& t = turns[ticket - base];
        if (!t.decided) nb::latch_turn(*f, x, y, t.by), t.decided = true;
        return t.by;
    }
    bool empty() const { return !used.load(std::memory_order_relaxed); }
};

// Per-list storage. Only this list's current mapped constant allocations
// are eligible. Inline vertices, padding and other lists are excluded.
class CameraRows {
    struct Range { unsigned char* data; uint32_t bytes; };
    std::vector<Range> constants;
    std::vector<nb::LatchRow> rows;
public:
    void reset() { constants.clear(); rows.clear(); }
    void track(unsigned char* data, uint32_t bytes) { constants.push_back({data, bytes}); }
    nb::LatchRow* reserve(const CameraScenes& scenes, uint32_t ticket, uint32_t n, const float* const* addresses) {
        if (!scenes.get(ticket) || !addresses || !n || n > 32768 - rows.size()) return nullptr;
        const auto start = rows.size();
        rows.resize(start + n);
        for (uint32_t i = 0; i < n; ++i) {
            const auto address = uintptr_t(addresses[i]);
            auto it = std::find_if(constants.rbegin(), constants.rend(), [&](Range r) {
                const auto offset = address - uintptr_t(r.data);
                return !(offset % 16) && r.bytes >= 16 && offset <= r.bytes - 16;
            });
            if (it == constants.rend()) { rows.resize(start); return nullptr; }
            auto& row = rows[start + i];
            row.to = uint32_t(address - uintptr_t(it->data));
            row.pad[0] = uint32_t(it.base() - constants.begin() - 1);
            row.pad[1] = ticket;
        }
        return rows.data() + start;
    }
    void apply(CameraScenes& scenes, int32_t x, int32_t y) const {
        uint32_t last = UINT32_MAX;
        const float* turn = nullptr;
        for (const auto& row : rows) {
            if (last != row.pad[1]) {
                if (!(turn = scenes.turn(row.pad[1], x, y))) continue;
                last = row.pad[1];
            }
            if (turn[0] == 0 && turn[1] == 0) continue;
            float result[4];
            nb::latch_value(row, turn, result);
            std::memcpy(constants[row.pad[0]].data + row.to, result, sizeof result);
        }
    }
};
}
