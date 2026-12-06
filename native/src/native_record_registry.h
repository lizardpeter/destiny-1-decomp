#pragma once
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace d1 {
// The native list attached to an engine command-list record: published as the list closes, taken by
// the submit. Publish/take transfer ownership once per record use.
template<class List>
class NativeRecordRegistry {
    std::mutex mutex_;
    std::unordered_map<uint64_t, List*> published_;
    std::vector<List*> abandoned_;
public:
    // Keys are the engine's command-list records.
    static constexpr bool key(uint64_t record) { return record != 0; }
    bool publish(uint64_t record, List* list) {
        if (!key(record) || !list) return false;
        std::lock_guard lock(mutex_);
        return published_.emplace(record, list).second;
    }
    List* take_record(uint64_t record) {
        if (!key(record)) return nullptr;
        std::lock_guard lock(mutex_);
        const auto it = published_.find(record);
        if (it == published_.end()) return nullptr;
        List* list = it->second;
        published_.erase(it);
        return list;
    }
    void abandon(List* list) {
        if (!list) return;
        std::lock_guard lock(mutex_);
        abandoned_.push_back(list);
    }
    std::vector<List*> take_abandoned() {
        std::lock_guard lock(mutex_);
        std::vector<List*> result;
        result.swap(abandoned_);
        return result;
    }
};
} // namespace d1
