// Simple-file buffers and the four-group scheduler. Proposed names and path (records/names.tsv).
#include <initializer_list>

#include "engine/io/file_async.h"
#include "engine/io/file_buffer_manager.h"

namespace d1::engine {
namespace {
using Allocate = D1_GAME_ABI uint8_t*(uint16_t, int32_t, uint64_t, int32_t, const char*, uint16_t*);
using InitPool = D1_GAME_ABI void(IndexListPool*, uint64_t, uint16_t, uint16_t, void*, IndexLink*);
using InitTable = D1_GAME_ABI void(void*, const char*, uint32_t, uint64_t, uint64_t, uint32_t,
                                  int32_t, uint16_t, int32_t, uint32_t, uint32_t);
using TableAction = D1_GAME_ABI void(void*);
using Move = D1_GAME_ABI void(IndexListPool*, IndexChain*, IndexChain*, uint16_t);
using Finish = D1_GAME_ABI void(uint64_t, uint32_t, uint64_t, uint32_t, uint32_t, uint32_t);
using RequestAction = D1_GAME_ABI void(uint32_t);

FileRequestQueue& queue() { return image_global<FileRequestQueue>(kFileRequestQueue); }
FileBufferManager& buffers() { return image_global<FileBufferManager>(kFileBufferManager); }
}  // namespace

D1_GAME_ABI void file_read_buffers_init(FileBufferManager* m, uint16_t limit) {
    m->limit = limit;
    for (auto& n : m->in_flight) n = 0;
    const auto size = image_global<uint32_t>(0x015b4d90);
    // B0343: 0007c2cf writes the allocation id to the global manager, even for a different receiver.
    auto* data = game_function<Allocate>(0x000af600)(0xffff, 1, 0x800u + 4u * size, 3,
        &image_global<char>(0x0160fd43), &buffers().buffer_allocation);
    game_function<InitPool>(0x00076d30)(&m->pool, sizeof(FileBuffer), 4, 0, m->buffers, m->links);
    m->active = {kNoNode, kNoNode, 0};
    // Advance to the next boundary even when the allocation already starts at one.
    const uintptr_t first = (uintptr_t(data) & ~uintptr_t(0x7ff)) + 0x800;
    for (int i = 0; i < 4; ++i) {
        auto& b = *m->pool.item<FileBuffer>(i);
        b.data = reinterpret_cast<uint8_t*>(first + uint64_t(i) * size);
        b.capacity = size;
    }
    m->enabled = 1;
}
D1_FAITHFUL(0007c2a0, file_read_buffers_init);

D1_GAME_ABI void file_request_services_init() {
    game_function<D1_GAME_ABI void(FileRequestQueue*)>(0x0007bc20)(&queue());
    auto init = game_function<InitTable>(0x00070530);
    auto& m = buffers();
    init(m.locations, &image_global<char>(0x0160fd5d), image_global<uint32_t>(0x01904ae8),
         0x114, 4, 0xffffffff, 0x30, 0x280, 0, 3, 0);
    init(m.accessors, &image_global<char>(0x0160fd74), image_global<uint32_t>(0x01904ad8),
         0x128, 8, 0xffffffff, 0x200, 0x280, 0, 3, 0);
    game_function<D1_GAME_ABI void(FileBufferManager*, uint16_t)>(0x0007c2a0)(&m, 10);
}
D1_FAITHFUL(0007cb10, file_request_services_init);

D1_GAME_ABI void file_read_buffers_invalidate(FileBufferManager* m, int32_t handle) {
    for (int i = 0; i < 4; ++i) {
        auto& b = *m->pool.item<FileBuffer>(i);
        if (b.handle != handle) continue;
        b.handle = game_function<D1_GAME_ABI int32_t()>(0x00001df0)();
        b.count = 0;
        b.offset = 0;
    }
}
D1_FAITHFUL(0007cbf0, file_read_buffers_invalidate);

D1_GAME_ABI void file_request_services_dispose() {
    game_function<D1_GAME_ABI void(FileRequestQueue*)>(0x0007bda0)(&queue());
    auto& m = buffers();
    for (int i = 0; i < 4; ++i) {
        auto& b = *m.pool.item<FileBuffer>(i);
        b.data = nullptr;
        b.capacity = 0;
    }
    m.enabled = 0;
    auto release = game_function<D1_GAME_ABI void(uint16_t)>(0x000af8f0);
    release(m.buffer_allocation);
    m.buffer_allocation = kNoNode;
    for (auto* table : {m.locations, m.accessors}) {
        game_function<TableAction>(0x0006e0d0)(table);
        game_function<TableAction>(0x0006fd50)(table);
    }
    if (m.allocation != kNoNode) {
        release(m.allocation);
        m.allocation = kNoNode;
    }
}
D1_FAITHFUL(0007cd00, file_request_services_dispose);

D1_GAME_ABI void file_request_age(uint32_t id) {
    auto& entry = *queue().pool->item<FileRequestEntry>(id);
    const auto now = game_function<D1_GAME_ABI uint64_t()>(0x00068e80)();
    const auto previous = entry.timestamp;
    const auto ticks_per_ms = game_function<D1_GAME_ABI int64_t()>(0x00068ea0)();
    auto& r = entry.base;
    if (!(entry.delay > 0.0f) || r.metadata.priority > 3) return;
    const int32_t busy = __atomic_load_n(&r.busy, __ATOMIC_RELAXED);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (busy || r.metadata.unknown_58 != 1 || r.flags.completed) return;
    const float elapsed = float(int64_t(now - previous)) / float(ticks_per_ms);
    if (!(elapsed >= entry.delay)) return;

    auto& q = queue();
    const auto& current = q.pool->item<FileRequestEntry>(id)->base.metadata;
    auto& group = q.groups[current.group];
    const int32_t priority = r.metadata.priority + 1;
    game_function<Move>(0x00077410)(q.pool, &group[current.priority], &group[priority], uint16_t(id));
    r.metadata.priority = priority;
    entry.timestamp = now;
}
D1_FAITHFUL(0007ce00, file_request_age);

D1_GAME_ABI bool file_request_service_priority(int32_t priority) {
    auto& q = queue();
    auto& m = buffers();
    for (int group = 0; group < 4; ++group) {
        auto* selected = image_global<FileRequestQueue*>(0x01a1f180);
        uint16_t id = selected->groups[group][priority].head;
        while (id != kNoNode) {
            // Completion and dispatch can unlink the current member.
            const uint16_t following = q.pool->links()[id].next;
            const auto& r = q.pool->item<FileRequestEntry>(id)->base;
            if (r.flags.cancelled) {
                game_function<Finish>(0x0007e090)(id, 1, 1, 0, 2, 3);
            } else if (m.in_flight[group] != m.limit &&
                       game_function<D1_GAME_ABI bool(uint32_t)>(0x0007d070)(id)) {
                game_function<RequestAction>(0x0007d370)(id);
            } else {
                game_function<RequestAction>(0x0007ce00)(id);
            }
            id = following;
        }
    }
    for (auto& group : q.groups)
        if (int32_t(group[priority].count) > 0) return true;
    return false;
}
D1_FAITHFUL(0007cf20, file_request_service_priority);

}  // namespace d1::engine
