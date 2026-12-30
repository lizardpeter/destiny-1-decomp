// Which pipeline a draw has, by a hash of everything it depends on. Thousands of draws a frame ask, on several threads at
// once, and nearly always for one that is there: they read without a lock. A pipeline is never destroyed.
#pragma once
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace d1::nb {

template <class T>
class PipelineMemo {
public:
    // An entry counts if its key is the same before and after its pipeline is read. Null: not in here.
    T* get(uint64_t key) const {
        for (size_t i = 0; i < kTries; ++i) {
            const Entry& e = entries_[(key + i) % kEntries];
            if (e.key.load(std::memory_order_acquire) != key) continue;
            T* const p = e.p.load(std::memory_order_acquire);
            if (e.key.load(std::memory_order_relaxed) == key) return p;
        }
        misses_.fetch_add(1, std::memory_order_relaxed);
        return nullptr;
    }
    // (into the last place it may be in if the others have another)
    void put(uint64_t key, T* p) {
        std::lock_guard lk(m_);
        for (size_t i = 0; i < kTries; ++i) {
            Entry& e = entries_[(key + i) % kEntries];
            const uint64_t had = e.key.load(std::memory_order_relaxed);
            if (had && had != key && i + 1 < kTries) continue;
            e.key.store(0, std::memory_order_release);  // (nobody takes the old key with the new pipeline)
            e.p.store(p, std::memory_order_release);
            e.key.store(key, std::memory_order_release);
            return;
        }
    }
    uint64_t take_misses() { return misses_.exchange(0, std::memory_order_relaxed); }

private:
    static constexpr size_t kEntries = 1u << 14, kTries = 4;
    struct Entry { std::atomic<uint64_t> key{0}; std::atomic<T*> p{nullptr}; };
    std::vector<Entry> entries_ = std::vector<Entry>(kEntries);
    std::mutex m_;  // for writing
    mutable std::atomic<uint64_t> misses_{0};
};

}  // namespace d1::nb
