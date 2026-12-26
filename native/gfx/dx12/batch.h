#pragma once
#include "engine/gfx/device_ring.h"
#include <array>
#include <atomic>
#include <cstring>
#include <span>
#include <stdexcept>
#include <type_traits>

namespace d1::dx12 {
using Record = engine::gfx::CmdListRecord;
using Order = std::span<Record* const>;

// The enhanced engine clears the old range storage on record allocation.
// Only a native ticket lives there on DX12. No GPU address or command data.
// The engine publishes the record's ready flag AFTER close(), and passes
// records in ring order on its submit thread, independently of worker order.
class Batch {
public:
    static constexpr unsigned capacity = std::extent_v<decltype(engine::gfx::GfxGlobals::records)>;
    static_assert(capacity == 32);
    using Slots = std::array<unsigned, capacity>;
    void start(unsigned n) {
        if (active || n > capacity) throw std::logic_error("invalid DX12 batch start");
        static std::atomic<uint64_t> generation{1};
        epoch = generation.fetch_add(1, std::memory_order_relaxed);
        count = n;
        next.store(0, std::memory_order_relaxed);
        complete.store(0, std::memory_order_relaxed);
        active = true;
    }
    uint64_t generation_id() const {
        if (!active) throw std::logic_error("no active DX12 frame");
        return epoch;
    }
    unsigned claim() {
        if (!active) throw std::logic_error("no DX12 batch");
        const auto i = next.fetch_add(1, std::memory_order_relaxed);
        if (i >= count) throw std::overflow_error("too many DX12 lists");
        return i;
    }
    void close(unsigned slot, Record& record) {
        if (!active || slot >= count || slot >= next.load(std::memory_order_relaxed))
            throw std::logic_error("invalid DX12 list slot");
        const Ticket ticket{epoch, slot};
        std::memcpy(record.dcb_ranges, &ticket, sizeof ticket);
        const uint32_t bit = 1u << slot;
        if (complete.fetch_or(bit, std::memory_order_release) & bit)
            throw std::logic_error("DX12 list closed twice");
    }
    // After the workers finish, one submitting thread consumes the entire
    // batch. Validate everything before handing any list to the GPU.
    // The caller owns the submit lock. Leave all entries intact on a gap,
    // a pending worker or a failed validation, including across uint32 wrap.
    bool take_frame(engine::gfx::GfxGlobals& g, Slots& slots, unsigned& size) {
        std::array<Record*, capacity> order{};
        for (unsigned i = 0; i < capacity; ++i) {
            auto* r = engine::gfx::ready_record(g, g.ring_tail + i);
            if (!r) return false;
            order[i] = r;
            if (!r->final_close) continue;
            const unsigned n = i + 1;
            if (n != next.load(std::memory_order_acquire) || n > count)
                throw std::logic_error("DX12 frame does not cover all claimed lists");
            slots = validate(Order(order.data(), n), n);
            for (unsigned j = 0; j < n; ++j) engine::gfx::consume_record(g);
            size = n;
            return true;
        }
        throw std::logic_error("DX12 frame missing final close");
    }
    Slots take(Order order) { return validate(order, count); }
private:
    Slots validate(Order order, unsigned count) {
        const auto expected = count == 32 ? UINT32_MAX : (1u << count) - 1;
        if (!active || order.size() != count || complete.load(std::memory_order_acquire) != expected)
            throw std::logic_error("incomplete DX12 batch");
        uint32_t seen = 0;
        Slots slots{};
        for (unsigned i = 0; i < count; ++i) {
            if (!order[i]) throw std::logic_error("null DX12 record");
            Ticket t;
            std::memcpy(&t, order[i]->dcb_ranges, sizeof t);
            if (t.epoch != epoch || t.slot >= count || (seen & (1u << t.slot)))
                throw std::logic_error("stale or duplicate DX12 record");
            seen |= 1u << t.slot;
            slots[i] = unsigned(t.slot);
        }
        active = false;
        return slots;
    }
    struct Ticket { uint64_t epoch, slot; };
    static_assert(sizeof(Ticket) <= sizeof(Record::dcb_ranges));
    uint64_t epoch = 0;
    unsigned count = 0;
    bool active = false;
    std::atomic<unsigned> next{0};
    std::atomic<uint32_t> complete{0};
};

// Each command list takes descriptor blocks, so a change of constants
// usually advances only a local cursor. Reset only after the frame fence.
struct TablePool {
    static constexpr unsigned capacity = 4096;
    static constexpr unsigned block = 16;
    std::atomic<unsigned> next{0};
    struct Cursor {
        unsigned at = 0, end = 0;
        unsigned acquire(TablePool& pool) {
            if (at == end) {
                const unsigned start = pool.next.fetch_add(block, std::memory_order_relaxed);
                if (start >= capacity) throw std::overflow_error("DX12 constant descriptor arena full");
                at = start;
                end = start + block;
            }
            return at++;
        }
    };
};
}
