#pragma once
#include <atomic>
#include <mutex>
#include <shared_mutex>
#include <utility>

namespace d1::ng {
// The engine's resources as its threads see them: held for change while an engine event replaces, moves or releases
// one (its object's fields and its native resource change together), for reading by a draw that takes one. Draws read
// on every thread at once and events are rare, so each thread reads through a lock of its own (its own cache line) and
// a change takes them all.
class ResourceGate {
    static constexpr unsigned kSlots = 16;
    struct alignas(64) Slot { std::shared_mutex m; } slot_[kSlots];
public:
    class Change {
        ResourceGate* gate_ = nullptr;
    public:
        Change() = default;
        explicit Change(ResourceGate& g) : gate_(&g) { for (auto& s : g.slot_) s.m.lock(); }
        Change(Change&& o) noexcept : gate_(std::exchange(o.gate_, nullptr)) {}
        Change& operator=(Change&& o) noexcept {
            if (this != &o) { if (gate_) unlock(); gate_ = std::exchange(o.gate_, nullptr); }
            return *this;
        }
        ~Change() { if (gate_) unlock(); }
        bool owns_lock() const { return gate_ != nullptr; }
        void unlock() { for (unsigned i = kSlots; i--;) gate_->slot_[i].m.unlock(); gate_ = nullptr; }
    };
    auto read() {
        static std::atomic<unsigned> next{0};
        thread_local const unsigned mine = next.fetch_add(1, std::memory_order_relaxed) % kSlots;
        return std::shared_lock(slot_[mine].m);
    }
    Change change() { return Change(*this); }
};
inline ResourceGate& resource_gate() {
    static auto* gate = new ResourceGate;  // (process lifetime, including late command-list teardown)
    return *gate;
}
}  // namespace d1::ng
